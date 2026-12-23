#include "editor/MainWindow.h"
#if IRRCRY_HAVE_NVIDIA_GL33_SHADER_RUNTIME
#include "shader_lang/NvidiaShaderRuntime.h"
#endif

#include <QApplication>
#include <QDebug>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStyleFactory>
#include <QMessageLogContext>
#include <QStandardPaths>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QDateTime>
#include <QMessageBox>
#include <exception>
#include <cstdlib>

#include <array>
#include <fstream>
#include <mutex>

namespace {

std::mutex gQtLogMutex;
QString gQtLogPath;

void editorQtMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    const char* level = "INFO";
    switch (type) {
        case QtDebugMsg: level = "DEBUG"; break;
        case QtInfoMsg: level = "INFO"; break;
        case QtWarningMsg: level = "WARNING"; break;
        case QtCriticalMsg: level = "CRITICAL"; break;
        case QtFatalMsg: level = "FATAL"; break;
    }
    const QString timestamp = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    {
        std::lock_guard lock(gQtLogMutex);
        if (!gQtLogPath.isEmpty()) {
            QFile file(gQtLogPath);
            if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                const QByteArray line = QStringLiteral("[%1] [%2] %3 (%4:%5, %6)\n")
                    .arg(timestamp, QString::fromLatin1(level), message,
                         QString::fromLocal8Bit(context.file ? context.file : ""))
                    .arg(context.line).arg(QString::fromLocal8Bit(context.function ? context.function : ""))
                    .toUtf8();
                file.write(line);
                file.flush();
            }
        }
    }
    if (type == QtFatalMsg) std::abort();
}

void loadEditorStylesheet(QApplication& app) {
    const QString appDir = QCoreApplication::applicationDirPath();
    const std::array<QString, 3> candidatePaths{{
        QDir(appDir).filePath(QStringLiteral("assets/themes/irrcry_dark.qss")),
        QDir::current().filePath(QStringLiteral("assets/themes/irrcry_dark.qss")),
        QDir(appDir).filePath(QStringLiteral("../assets/themes/irrcry_dark.qss"))
    }};

    for (const QString& path : candidatePaths) {
        QFile qssFile(path);
        if (qssFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            app.setStyleSheet(QString::fromUtf8(qssFile.readAll()));
            return;
        }
    }
}

} // namespace

int main(int argc, char* argv[]) {
#if IRRCRY_HAVE_NVIDIA_GL33_SHADER_RUNTIME
    // NVIDIA reads these variables while initializing its GL driver. Set them
    // before QApplication, Irrlicht or any viewport creates an OpenGL context.
    std::string shaderCacheError;
    (void)irrcry::shader::nvidia::configureNvidiaShaderDiskCache(&shaderCacheError);
#endif
    QApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough
    );

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("IrrCry Editor"));
    QCoreApplication::setApplicationName(QStringLiteral("IrrCry Editor"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.1.0"));

    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString logDirectory = QDir(appData).filePath(QStringLiteral("logs"));
    QDir().mkpath(logDirectory);
    gQtLogPath = QDir(logDirectory).filePath(QStringLiteral("qt-messages.log"));
    qInstallMessageHandler(editorQtMessageHandler);

    const bool safeMode = QCoreApplication::arguments().contains(QStringLiteral("--safe-mode"));
    app.setProperty("irrcry.safeMode", safeMode);
    if (safeMode) qInfo("IrrCry Editor started in safe mode; static third-party plugins are skipped.");

    if (auto* fusionStyle = QStyleFactory::create(QStringLiteral("Fusion"))) {
        app.setStyle(fusionStyle);
    }

    loadEditorStylesheet(app);

    try {
        irrcry::editor::MainWindow mainWindow;
        mainWindow.show();
        return app.exec();
    } catch (const std::exception& exception) {
        const QString message = QString::fromUtf8(exception.what());
        qCritical().noquote() << "Unhandled exception during editor startup:" << message;
        QMessageBox::critical(nullptr, QStringLiteral("IrrCry Editor — Startup Failure"),
            message + QStringLiteral("\n\nA diagnostic log was written to: ") + gQtLogPath);
        return EXIT_FAILURE;
    } catch (...) {
        qCritical("Unhandled unknown exception during editor startup.");
        QMessageBox::critical(nullptr, QStringLiteral("IrrCry Editor — Startup Failure"),
            QStringLiteral("An unknown startup exception occurred. See the diagnostic log: ") + gQtLogPath);
        return EXIT_FAILURE;
    }
}
