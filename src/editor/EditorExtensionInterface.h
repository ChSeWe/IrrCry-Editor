#pragma once

#include <QString>
#include <QtPlugin>

class QMainWindow;

namespace irrcry::editor {

/** ABI contract for optional, separately compiled editor extensions.
 *  Extensions must be built against the same Qt major and IrrCry Editor SDK.
 */
class IEditorExtension {
public:
    virtual ~IEditorExtension() = default;
    [[nodiscard]] virtual QString extensionId() const = 0;
    virtual bool initialize(QMainWindow* editor, QString* errorMessage) = 0;
    virtual void shutdown() = 0;
};

} // namespace irrcry::editor

#define IRCRY_EDITOR_EXTENSION_IID "org.irrcry.editor.IEditorExtension/1.0"
Q_DECLARE_INTERFACE(irrcry::editor::IEditorExtension, IRCRY_EDITOR_EXTENSION_IID)
