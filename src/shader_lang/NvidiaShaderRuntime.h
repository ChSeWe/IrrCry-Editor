#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::shader::nvidia {

struct DriverInfo final {
    std::string vendor;
    std::string renderer;
    std::string version;
    [[nodiscard]] std::string fingerprint() const;
};

struct Capabilities final {
    bool openGl33OrNewer{};
    bool programBinary{};             // GL_ARB_get_program_binary
    bool parallelShaderCompile{};     // GL_ARB_parallel_shader_compile (informational)
    bool separateShaderObjects{};     // GL_ARB_separate_shader_objects (informational)
    bool syncObjects{};
    bool nvidiaDriver{};
};

struct ContextHooks final {
    // Called on the single shader worker thread. Must create and make current a
    // context sharing objects with the render context. No Qt/OpenGL call is made
    // before this callback succeeds.
    std::function<bool(std::string*)> createAndMakeWorkerCurrent;
    std::function<void()> destroyWorkerContext;
    std::function<void*(const char*)> getProcAddress;
    // Called by prepareForRender on the render thread. A successful wait uses
    // glWaitSync (server-side wait), never glFinish.
    std::function<bool(std::string*)> makeRenderContextCurrent;
    std::function<void()> doneRenderContextCurrent;
};

struct RuntimeOptions final {
    std::filesystem::path binaryCacheDirectory;
    std::size_t maxResidentPrograms{9};
    std::size_t maxBinaryBytes{64u * 1024u * 1024u};
    std::size_t maxQueuedJobs{128};
};

struct SyncToken final {
    std::uintptr_t handle{};
    std::atomic_bool consumed{false};
};

struct ProgramArtifact final {
    bool success{};
    std::uint64_t key{};
    std::uint32_t program{};
    bool loadedFromBinary{};
    bool binaryCached{};
    Capabilities capabilities;
    DriverInfo driver;
    std::shared_ptr<SyncToken> readyToken;
    std::string diagnostics;
};

class IProgramBackend {
public:
    virtual ~IProgramBackend() = default;
    virtual bool initializeWorkerContext(std::string* error) = 0;
    virtual void shutdownWorkerContext() noexcept = 0;
    [[nodiscard]] virtual DriverInfo driverInfo() const = 0;
    [[nodiscard]] virtual Capabilities capabilities() const = 0;
    virtual bool loadProgramBinary(std::uint32_t format, const std::vector<std::byte>& bytes,
                                   std::uint32_t& program, std::uintptr_t& sync,
                                   std::string* error) = 0;
    virtual bool compileAndLink(std::string_view vertex, std::string_view fragment,
                                std::uint32_t& program, std::uintptr_t& sync,
                                std::string* error) = 0;
    virtual bool extractProgramBinary(std::uint32_t program, std::uint32_t& format,
                                      std::vector<std::byte>& bytes, std::string* error) = 0;
    virtual bool prepareProgramForRender(std::uintptr_t sync, std::string* error) = 0;
    virtual void discardSync(std::uintptr_t sync) noexcept = 0;
    virtual void deleteProgram(std::uint32_t program) noexcept = 0;
};

// Concrete OpenGL 3.3 backend. All GL entry points are loaded through the
// supplied resolver, so this library has no direct dependency on Qt, GLEW or a
// platform OpenGL import library. Context ownership remains with the host.
class NvidiaOpenGLProgramBackend final : public IProgramBackend {
public:
    explicit NvidiaOpenGLProgramBackend(ContextHooks hooks);
    ~NvidiaOpenGLProgramBackend() override;
    NvidiaOpenGLProgramBackend(const NvidiaOpenGLProgramBackend&) = delete;
    NvidiaOpenGLProgramBackend& operator=(const NvidiaOpenGLProgramBackend&) = delete;

    bool initializeWorkerContext(std::string* error) override;
    void shutdownWorkerContext() noexcept override;
    [[nodiscard]] DriverInfo driverInfo() const override;
    [[nodiscard]] Capabilities capabilities() const override;
    bool loadProgramBinary(std::uint32_t format, const std::vector<std::byte>& bytes,
                           std::uint32_t& program, std::uintptr_t& sync,
                           std::string* error) override;
    bool compileAndLink(std::string_view vertex, std::string_view fragment,
                        std::uint32_t& program, std::uintptr_t& sync,
                        std::string* error) override;
    bool extractProgramBinary(std::uint32_t program, std::uint32_t& format,
                              std::vector<std::byte>& bytes, std::string* error) override;
    bool prepareProgramForRender(std::uintptr_t sync, std::string* error) override;
    void discardSync(std::uintptr_t sync) noexcept override;
    void deleteProgram(std::uint32_t program) noexcept override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// A single-worker asynchronous shader-program manager. Jobs with identical
// vertex/fragment source are deduplicated. Binary cache files are keyed by both
// source and driver fingerprint. At most maxResidentPrograms are kept until
// explicitly released by key.
class NvidiaShaderRuntime final {
public:
    explicit NvidiaShaderRuntime(std::unique_ptr<IProgramBackend> backend,
                                 RuntimeOptions options = {});
    ~NvidiaShaderRuntime();
    NvidiaShaderRuntime(const NvidiaShaderRuntime&) = delete;
    NvidiaShaderRuntime& operator=(const NvidiaShaderRuntime&) = delete;

    [[nodiscard]] std::shared_future<ProgramArtifact> compileAsync(
        std::string vertexSource, std::string fragmentSource);
    bool prepareForRender(const ProgramArtifact& artifact, std::string* error = nullptr);
    void release(std::uint64_t key);
    void stop() noexcept;
    [[nodiscard]] bool workerReady() const noexcept;
    [[nodiscard]] std::string workerError() const;
    [[nodiscard]] std::size_t residentProgramCount() const noexcept;
    [[nodiscard]] static std::uint64_t sourceKey(std::string_view vertex,
                                                 std::string_view fragment) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Call before QApplication / Irrlicht / any OpenGL driver context is created.
// Explicitly supplied NVIDIA variables are preserved.
bool configureNvidiaShaderDiskCache(std::string* error = nullptr);

} // namespace irrcry::shader::nvidia
