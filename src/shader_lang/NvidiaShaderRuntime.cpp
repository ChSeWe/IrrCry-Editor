#include "shader_lang/NvidiaShaderRuntime.h"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <iomanip>
#include <limits>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <utility>

#if defined(_WIN32)
#  include <cstdlib>
#else
#  include <cstdlib>
#  include <unistd.h>
#endif

namespace irrcry::shader::nvidia {
namespace {
constexpr std::array<char, 8> kCacheMagic{{'I','R','C','G','L','B','I','N'}};
constexpr std::uint32_t kCacheVersion = 1;
constexpr std::uint32_t GL_VERTEX_SHADER = 0x8B31;
constexpr std::uint32_t GL_FRAGMENT_SHADER = 0x8B30;
constexpr std::uint32_t GL_COMPILE_STATUS = 0x8B81;
constexpr std::uint32_t GL_LINK_STATUS = 0x8B82;
constexpr std::uint32_t GL_INFO_LOG_LENGTH = 0x8B84;
constexpr std::uint32_t GL_PROGRAM_BINARY_LENGTH = 0x8741;
constexpr std::uint32_t GL_PROGRAM_BINARY_RETRIEVABLE_HINT = 0x8257;
constexpr std::uint32_t GL_NUM_EXTENSIONS = 0x821D;
constexpr std::uint32_t GL_VERSION = 0x1F02;
constexpr std::uint32_t GL_VENDOR = 0x1F00;
constexpr std::uint32_t GL_RENDERER = 0x1F01;
constexpr std::uint32_t GL_SYNC_GPU_COMMANDS_COMPLETE = 0x9117;
constexpr std::uint64_t GL_TIMEOUT_IGNORED = ~std::uint64_t{0};
constexpr std::uint32_t GL_TRUE = 1;
constexpr std::uint32_t GL_FALSE = 0;

std::uint64_t hashBytes(std::string_view bytes, std::uint64_t seed = 1469598103934665603ull) noexcept {
    auto h = seed;
    for (const char rawByte : bytes) { h ^= static_cast<unsigned char>(rawByte); h *= 1099511628211ull; }
    return h;
}
std::string hex(std::uint64_t value) {
    std::ostringstream out; out << std::hex << std::setw(16) << std::setfill('0') << value; return out.str();
}
std::uint64_t hashDriver(std::string_view driver) noexcept { return hashBytes(driver); }
std::filesystem::path defaultCacheDirectory() {
#if defined(_WIN32)
    if (const char* base = std::getenv("LOCALAPPDATA"); base && *base)
        return std::filesystem::path(base) / "IrrCryEditor" / "Cache" / "GLProgramBinary";
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / "Library" / "Caches" / "IrrCryEditor" / "GLProgramBinary";
#else
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg)
        return std::filesystem::path(xdg) / "irrcry" / "gl-program-binary";
    if (const char* home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / ".cache" / "irrcry" / "gl-program-binary";
#endif
    return std::filesystem::temp_directory_path() / "irrcry-gl-program-binary";
}
bool versionAtLeast33(std::string_view version) noexcept {
    unsigned major = 0, minor = 0;
    const auto dot = version.find('.');
    if (dot == std::string_view::npos) return false;
    std::size_t end = dot + 1;
    while (end < version.size() && version[end] >= '0' && version[end] <= '9') ++end;
    if (end == dot + 1) return false;
    try {
        major = static_cast<unsigned>(std::stoul(std::string(version.substr(0, dot))));
        minor = static_cast<unsigned>(std::stoul(std::string(version.substr(dot + 1, end - dot - 1))));
    } catch (...) { return false; }
    return major > 3 || (major == 3 && minor >= 3);
}
bool writeU32(std::ostream& out, std::uint32_t value) {
    for (unsigned i = 0; i != 4; ++i) out.put(static_cast<char>((value >> (i * 8u)) & 0xffu));
    return static_cast<bool>(out);
}
bool writeU64(std::ostream& out, std::uint64_t value) {
    for (unsigned i = 0; i != 8; ++i) out.put(static_cast<char>((value >> (i * 8u)) & 0xffu));
    return static_cast<bool>(out);
}
bool readU32(std::istream& in, std::uint32_t& value) {
    value = 0; for (unsigned i = 0; i != 4; ++i) { const int c = in.get(); if (c == EOF) return false; value |= static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << (i * 8u); }
    return true;
}
bool readU64(std::istream& in, std::uint64_t& value) {
    value = 0; for (unsigned i = 0; i != 8; ++i) { const int c = in.get(); if (c == EOF) return false; value |= static_cast<std::uint64_t>(static_cast<unsigned char>(c)) << (i * 8u); }
    return true;
}
bool saveBinary(const std::filesystem::path& path, std::uint64_t sourceKey,
                std::uint64_t driverKey, std::uint32_t format,
                const std::vector<std::byte>& bytes, std::string* error) {
    try {
        std::filesystem::create_directories(path.parent_path());
        auto tmp = path; tmp += ".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("cannot create program binary cache file");
            out.write(kCacheMagic.data(), static_cast<std::streamsize>(kCacheMagic.size()));
            if (!writeU32(out, kCacheVersion) || !writeU32(out, format) ||
                !writeU64(out, sourceKey) || !writeU64(out, driverKey) ||
                !writeU64(out, static_cast<std::uint64_t>(bytes.size())))
                throw std::runtime_error("cannot write program binary cache header");
            if (!bytes.empty()) out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            out.flush();
            if (!out) throw std::runtime_error("cannot flush program binary cache file");
        }
        std::error_code ec;
#if defined(_WIN32)
        std::filesystem::remove(path, ec); ec.clear();
#endif
        std::filesystem::rename(tmp, path, ec);
        if (ec) { std::filesystem::remove(tmp); throw std::runtime_error("cannot atomically publish program binary: " + ec.message()); }
        return true;
    } catch (const std::exception& e) { if (error) *error = e.what(); return false; }
}
bool loadBinary(const std::filesystem::path& path, std::uint64_t expectedSource,
                std::uint64_t expectedDriver, std::size_t maxBytes,
                std::uint32_t& format, std::vector<std::byte>& bytes) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::array<char, 8> magic{}; in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    std::uint32_t version{}; std::uint64_t source{}, driver{}, size{};
    if (!in || magic != kCacheMagic || !readU32(in, version) || version != kCacheVersion ||
        !readU32(in, format) || !readU64(in, source) || !readU64(in, driver) || !readU64(in, size) ||
        source != expectedSource || driver != expectedDriver || size == 0 || size > maxBytes ||
        size > static_cast<std::uint64_t>(std::numeric_limits<std::streamsize>::max())) return false;
    bytes.resize(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!in || in.peek() != EOF) { bytes.clear(); return false; }
    return true;
}
std::shared_future<ProgramArtifact> readyFuture(ProgramArtifact value) {
    std::promise<ProgramArtifact> promise; promise.set_value(std::move(value)); return promise.get_future().share();
}
}

std::string DriverInfo::fingerprint() const {
    return vendor + "|" + renderer + "|" + version;
}

// ---------------------------- Runtime --------------------------------------
struct NvidiaShaderRuntime::Impl final {
    std::unique_ptr<IProgramBackend> backend;
    RuntimeOptions options;
    mutable std::mutex mutex;
    std::condition_variable cv;
    std::deque<std::function<void()>> queue;
    std::unordered_map<std::uint64_t, std::shared_future<ProgramArtifact>> inFlight;
    std::unordered_map<std::uint64_t, std::shared_future<ProgramArtifact>> resident;
    std::thread worker;
    bool stopping{};
    bool ready{};
    std::string initError;

    Impl(std::unique_ptr<IProgramBackend> b, RuntimeOptions o)
        : backend(std::move(b)), options(std::move(o)), worker([this] { run(); }) {}

    void run() noexcept {
        std::string error;
        const bool ok = backend && backend->initializeWorkerContext(&error);
        {
            std::lock_guard lock(mutex); ready = ok; initError = ok ? std::string{} : (error.empty() ? "shader worker context initialization failed" : error);
        }
        cv.notify_all();
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock lock(mutex);
                cv.wait(lock, [this] { return stopping || !queue.empty(); });
                if (queue.empty() && stopping) break;
                job = std::move(queue.front()); queue.pop_front();
            }
            try { job(); } catch (...) { /* jobs own and complete their promises */ }
        }
        if (backend && ok) {
            std::vector<std::uint32_t> programs;
            {
                std::lock_guard lock(mutex);
                for (const auto& [key, future] : resident) {
                    (void)key;
                    try {
                        const auto artifact = future.get();
                        if (artifact.readyToken && artifact.readyToken->handle != 0)
                            backend->discardSync(artifact.readyToken->handle);
                        if (artifact.program) programs.push_back(artifact.program);
                    } catch (...) {}
                }
                resident.clear();
            }
            for (const auto program : programs) backend->deleteProgram(program);
            backend->shutdownWorkerContext();
        }
    }

    std::filesystem::path cachePath(std::uint64_t key) const {
        const auto driver = backend->driverInfo().fingerprint();
        return options.binaryCacheDirectory / (hex(hashDriver(driver)) + "-" + hex(key) + ".glbin");
    }
};

NvidiaShaderRuntime::NvidiaShaderRuntime(std::unique_ptr<IProgramBackend> backend, RuntimeOptions options)
    : impl_(std::make_unique<Impl>(std::move(backend), std::move(options))) {
    if (impl_->options.maxResidentPrograms == 0) impl_->options.maxResidentPrograms = 1;
    if (impl_->options.maxQueuedJobs == 0) impl_->options.maxQueuedJobs = 1;
    if (impl_->options.maxBinaryBytes == 0) impl_->options.maxBinaryBytes = 1;
    if (impl_->options.binaryCacheDirectory.empty()) impl_->options.binaryCacheDirectory = defaultCacheDirectory();
}
NvidiaShaderRuntime::~NvidiaShaderRuntime() { stop(); }

std::uint64_t NvidiaShaderRuntime::sourceKey(std::string_view vertex, std::string_view fragment) noexcept {
    auto h = hashBytes(vertex);
    h ^= 0x9e3779b97f4a7c15ull; h *= 1099511628211ull;
    return hashBytes(fragment, h);
}

std::shared_future<ProgramArtifact> NvidiaShaderRuntime::compileAsync(std::string vertex, std::string fragment) {
    const auto key = sourceKey(vertex, fragment);
    std::lock_guard lock(impl_->mutex);
    if (const auto it = impl_->resident.find(key); it != impl_->resident.end()) return it->second;
    if (const auto it = impl_->inFlight.find(key); it != impl_->inFlight.end()) return it->second;
    if (impl_->stopping) {
        ProgramArtifact a; a.key = key; a.diagnostics = "shader runtime is stopping"; return readyFuture(std::move(a));
    }
    if (impl_->resident.size() + impl_->inFlight.size() >= impl_->options.maxResidentPrograms) {
        ProgramArtifact a; a.key = key; a.diagnostics = "resident shader program limit reached; release an unused program before compiling another"; return readyFuture(std::move(a));
    }
    if (impl_->queue.size() >= impl_->options.maxQueuedJobs) {
        ProgramArtifact a; a.key = key; a.diagnostics = "shader compile queue is full"; return readyFuture(std::move(a));
    }
    auto promise = std::make_shared<std::promise<ProgramArtifact>>();
    auto future = promise->get_future().share();
    impl_->inFlight.emplace(key, future);
    auto* state = impl_.get();
    impl_->queue.emplace_back([state, key, vertex = std::move(vertex), fragment = std::move(fragment), promise]() mutable {
        ProgramArtifact artifact; artifact.key = key;
        {
            std::lock_guard stateLock(state->mutex);
            artifact.capabilities = state->backend ? state->backend->capabilities() : Capabilities{};
            artifact.driver = state->backend ? state->backend->driverInfo() : DriverInfo{};
            if (!state->ready) artifact.diagnostics = state->initError.empty() ? "shader backend unavailable" : state->initError;
        }
        if (artifact.diagnostics.empty()) {
            std::string error;
            std::uint32_t program{}; std::uintptr_t sync{}; std::uint32_t format{};
            std::vector<std::byte> binary;
            bool loaded = false;
            const auto path = state->cachePath(key);
            const auto driverKey = hashDriver(artifact.driver.fingerprint());
            if (artifact.capabilities.programBinary && loadBinary(path, key, driverKey, state->options.maxBinaryBytes, format, binary)) {
                loaded = state->backend->loadProgramBinary(format, binary, program, sync, &error);
                if (!loaded) { program = 0; sync = 0; error.clear(); }
            }
            if (!loaded) {
                if (!state->backend->compileAndLink(vertex, fragment, program, sync, &error)) {
                    artifact.diagnostics = error.empty() ? "OpenGL shader compile/link failed" : error;
                } else if (artifact.capabilities.programBinary) {
                    std::uint32_t binaryFormat{}; std::vector<std::byte> compiledBinary; std::string cacheError;
                    if (state->backend->extractProgramBinary(program, binaryFormat, compiledBinary, &cacheError) &&
                        !compiledBinary.empty() && compiledBinary.size() <= state->options.maxBinaryBytes) {
                        artifact.binaryCached = saveBinary(path, key, driverKey, binaryFormat, compiledBinary, &cacheError);
                    }
                }
            }
            if (artifact.diagnostics.empty()) {
                artifact.success = true; artifact.program = program; artifact.loadedFromBinary = loaded;
                if (sync != 0) { artifact.readyToken = std::make_shared<SyncToken>(); artifact.readyToken->handle = sync; }
            }
        }
        {
            std::lock_guard stateLock(state->mutex);
            state->inFlight.erase(key);
            if (artifact.success) state->resident.emplace(key, readyFuture(artifact));
        }
        promise->set_value(std::move(artifact));
    });
    impl_->cv.notify_one();
    return future;
}

bool NvidiaShaderRuntime::prepareForRender(const ProgramArtifact& artifact, std::string* error) {
    if (!artifact.success || !artifact.program) { if (error) *error = "cannot prepare an unsuccessful shader program"; return false; }
    if (!artifact.readyToken || artifact.readyToken->handle == 0) return true;
    bool expected = false;
    if (!artifact.readyToken->consumed.compare_exchange_strong(expected, true)) return true;
    if (!impl_->backend->prepareProgramForRender(artifact.readyToken->handle, error)) {
        artifact.readyToken->consumed.store(false);
        return false;
    }
    artifact.readyToken->handle = 0;
    return true;
}

void NvidiaShaderRuntime::release(std::uint64_t key) {
    std::lock_guard lock(impl_->mutex);
    const auto it = impl_->resident.find(key);
    if (it == impl_->resident.end()) return;
    ProgramArtifact artifact;
    try { artifact = it->second.get(); } catch (...) { impl_->resident.erase(it); return; }
    impl_->resident.erase(it);
    if (!artifact.program || impl_->stopping) return;
    const auto sync = artifact.readyToken ? artifact.readyToken->handle : 0;
    impl_->queue.emplace_back([state = impl_.get(), program = artifact.program, sync] {
        if (sync) state->backend->discardSync(sync);
        state->backend->deleteProgram(program);
    });
    impl_->cv.notify_one();
}

void NvidiaShaderRuntime::stop() noexcept {
    if (!impl_ || !impl_->worker.joinable()) return;
    {
        std::lock_guard lock(impl_->mutex);
        impl_->stopping = true;
    }
    impl_->cv.notify_all();
    impl_->worker.join();
}
bool NvidiaShaderRuntime::workerReady() const noexcept { std::lock_guard lock(impl_->mutex); return impl_->ready; }
std::string NvidiaShaderRuntime::workerError() const { std::lock_guard lock(impl_->mutex); return impl_->initError; }
std::size_t NvidiaShaderRuntime::residentProgramCount() const noexcept { std::lock_guard lock(impl_->mutex); return impl_->resident.size(); }

// ----------------------- OpenGL 3.3 backend --------------------------------
struct NvidiaOpenGLProgramBackend::Impl final {
    using GLenum = unsigned int; using GLuint = unsigned int; using GLint = int; using GLsizei = int;
    using GLchar = char; using GLboolean = unsigned char; using GLbitfield = unsigned int; using GLuint64 = unsigned long long; using GLsync = void*;
    ContextHooks hooks;
    DriverInfo driver;
    Capabilities caps;
    bool contextCreated{};

#define IRRCRY_GL_FN(ret, name, args) using name##Fn = ret (*) args; name##Fn name{}
    IRRCRY_GL_FN(const unsigned char*, GetString, (GLenum));
    IRRCRY_GL_FN(const unsigned char*, GetStringi, (GLenum, GLuint));
    IRRCRY_GL_FN(void, GetIntegerv, (GLenum, GLint*));
    IRRCRY_GL_FN(GLuint, CreateShader, (GLenum));
    IRRCRY_GL_FN(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*));
    IRRCRY_GL_FN(void, CompileShader, (GLuint));
    IRRCRY_GL_FN(void, GetShaderiv, (GLuint, GLenum, GLint*));
    IRRCRY_GL_FN(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*));
    IRRCRY_GL_FN(void, DeleteShader, (GLuint));
    IRRCRY_GL_FN(GLuint, CreateProgram, ());
    IRRCRY_GL_FN(void, AttachShader, (GLuint, GLuint));
    IRRCRY_GL_FN(void, LinkProgram, (GLuint));
    IRRCRY_GL_FN(void, GetProgramiv, (GLuint, GLenum, GLint*));
    IRRCRY_GL_FN(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*));
    IRRCRY_GL_FN(void, DeleteProgram, (GLuint));
    IRRCRY_GL_FN(void, ProgramParameteri, (GLuint, GLenum, GLint));
    IRRCRY_GL_FN(void, GetProgramBinary, (GLuint, GLsizei, GLsizei*, GLenum*, void*));
    IRRCRY_GL_FN(void, ProgramBinary, (GLuint, GLenum, const void*, GLsizei));
    IRRCRY_GL_FN(GLsync, FenceSync, (GLenum, GLbitfield));
    IRRCRY_GL_FN(void, Flush, ());
    IRRCRY_GL_FN(void, WaitSync, (GLsync, GLbitfield, GLuint64));
    IRRCRY_GL_FN(void, DeleteSync, (GLsync));
#undef IRRCRY_GL_FN

    explicit Impl(ContextHooks value) : hooks(std::move(value)) {}
    template<class T> bool load(T& target, const char* name, bool required, std::string* error) {
        target = hooks.getProcAddress ? reinterpret_cast<T>(hooks.getProcAddress(name)) : nullptr;
        if (!target && required) { if (error) *error = std::string("missing OpenGL entry point: ") + name; return false; }
        return true;
    }
    bool hasExtension(std::string_view name) const {
        GLint count{}; GetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (GLint i = 0; i < count; ++i) {
            const auto* ext = GetStringi(0x1F03, static_cast<GLuint>(i));
            if (ext && name == reinterpret_cast<const char*>(ext)) return true;
        }
        return false;
    }
    std::string shaderLog(GLuint shader) const {
        GLint len{}; GetShaderiv(shader, GL_INFO_LOG_LENGTH, &len);
        if (len <= 1) return {};
        std::string out(static_cast<std::size_t>(len), '\0'); GLsizei written{};
        GetShaderInfoLog(shader, len, &written, out.data()); out.resize(written > 0 ? static_cast<std::size_t>(written) : 0); return out;
    }
    std::string programLog(GLuint program) const {
        GLint len{}; GetProgramiv(program, GL_INFO_LOG_LENGTH, &len);
        if (len <= 1) return {};
        std::string out(static_cast<std::size_t>(len), '\0'); GLsizei written{};
        GetProgramInfoLog(program, len, &written, out.data()); out.resize(written > 0 ? static_cast<std::size_t>(written) : 0); return out;
    }
    bool finishProgram(GLuint program, std::uintptr_t& sync, std::string* error) {
        auto fence = FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (!fence) { DeleteProgram(program); if (error) *error = "glFenceSync failed for shader program"; return false; }
        Flush(); sync = reinterpret_cast<std::uintptr_t>(fence); return true;
    }
    bool compileStage(GLenum type, std::string_view source, GLuint& shader, std::string* error) {
        if (source.empty() || source.size() > static_cast<std::size_t>(std::numeric_limits<GLint>::max())) {
            if (error) *error = "shader source is empty or exceeds OpenGL's length limit";
            return false;
        }
        shader = CreateShader(type);
        if (!shader) { if (error) *error = "glCreateShader failed"; return false; }
        const char* data = source.data(); const GLint len = static_cast<GLint>(source.size());
        ShaderSource(shader, 1, &data, &len); CompileShader(shader);
        GLint compiled{}; GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
        if (compiled != static_cast<GLint>(GL_TRUE)) { if (error) *error = shaderLog(shader); DeleteShader(shader); shader = 0; return false; }
        return true;
    }
};

NvidiaOpenGLProgramBackend::NvidiaOpenGLProgramBackend(ContextHooks hooks) : impl_(std::make_unique<Impl>(std::move(hooks))) {}
NvidiaOpenGLProgramBackend::~NvidiaOpenGLProgramBackend() { shutdownWorkerContext(); }

bool NvidiaOpenGLProgramBackend::initializeWorkerContext(std::string* error) {
    if (!impl_->hooks.createAndMakeWorkerCurrent || !impl_->hooks.destroyWorkerContext || !impl_->hooks.getProcAddress) {
        if (error) *error = "shared OpenGL context hooks are incomplete";
        return false;
    }
    if (!impl_->hooks.createAndMakeWorkerCurrent(error)) return false;
    impl_->contextCreated = true;
#define LOAD_GL(field, required) if (!impl_->load(impl_->field, "gl" #field, required, error)) { shutdownWorkerContext(); return false; }
    LOAD_GL(GetString, true); LOAD_GL(GetStringi, true); LOAD_GL(GetIntegerv, true);
    LOAD_GL(CreateShader, true); LOAD_GL(ShaderSource, true); LOAD_GL(CompileShader, true); LOAD_GL(GetShaderiv, true);
    LOAD_GL(GetShaderInfoLog, true); LOAD_GL(DeleteShader, true); LOAD_GL(CreateProgram, true); LOAD_GL(AttachShader, true);
    LOAD_GL(LinkProgram, true); LOAD_GL(GetProgramiv, true); LOAD_GL(GetProgramInfoLog, true); LOAD_GL(DeleteProgram, true);
    LOAD_GL(ProgramParameteri, false); LOAD_GL(GetProgramBinary, false); LOAD_GL(ProgramBinary, false);
    LOAD_GL(FenceSync, true); LOAD_GL(Flush, true); LOAD_GL(WaitSync, true); LOAD_GL(DeleteSync, true);
#undef LOAD_GL
    const auto* vendor = impl_->GetString(GL_VENDOR); const auto* renderer = impl_->GetString(GL_RENDERER); const auto* version = impl_->GetString(GL_VERSION);
    impl_->driver.vendor = vendor ? reinterpret_cast<const char*>(vendor) : "unknown";
    impl_->driver.renderer = renderer ? reinterpret_cast<const char*>(renderer) : "unknown";
    impl_->driver.version = version ? reinterpret_cast<const char*>(version) : "unknown";
    impl_->caps.openGl33OrNewer = versionAtLeast33(impl_->driver.version);
    impl_->caps.nvidiaDriver = impl_->driver.vendor.find("NVIDIA") != std::string::npos;
    impl_->caps.syncObjects = true;
    const bool binaryExt = impl_->hasExtension("GL_ARB_get_program_binary");
    impl_->caps.programBinary = binaryExt && impl_->ProgramParameteri && impl_->GetProgramBinary && impl_->ProgramBinary;
    impl_->caps.parallelShaderCompile = impl_->hasExtension("GL_ARB_parallel_shader_compile");
    impl_->caps.separateShaderObjects = impl_->hasExtension("GL_ARB_separate_shader_objects");
    if (!impl_->caps.openGl33OrNewer) { if (error) *error = "NVIDIA shader target requires OpenGL 3.3 Core or newer"; shutdownWorkerContext(); return false; }
    if (!impl_->caps.nvidiaDriver && error) *error = "OpenGL vendor is not NVIDIA; GLSL 330 fallback remains available";
    return true;
}

void NvidiaOpenGLProgramBackend::shutdownWorkerContext() noexcept {
    if (impl_ && impl_->contextCreated) {
        try { impl_->hooks.destroyWorkerContext(); } catch (...) {}
        impl_->contextCreated = false;
    }
}
DriverInfo NvidiaOpenGLProgramBackend::driverInfo() const { return impl_->driver; }
Capabilities NvidiaOpenGLProgramBackend::capabilities() const { return impl_->caps; }

bool NvidiaOpenGLProgramBackend::loadProgramBinary(std::uint32_t format, const std::vector<std::byte>& bytes,
                                                    std::uint32_t& program, std::uintptr_t& sync, std::string* error) {
    if (!impl_->caps.programBinary || bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return false;
    const auto handle = impl_->CreateProgram(); if (!handle) { if (error) *error = "glCreateProgram failed for binary"; return false; }
    impl_->ProgramBinary(handle, format, bytes.data(), static_cast<int>(bytes.size()));
    Impl::GLint linked{}; impl_->GetProgramiv(handle, GL_LINK_STATUS, &linked);
    if (linked != static_cast<Impl::GLint>(GL_TRUE)) { if (error) *error = impl_->programLog(handle); impl_->DeleteProgram(handle); return false; }
    if (!impl_->finishProgram(handle, sync, error)) return false;
    program = handle; return true;
}

bool NvidiaOpenGLProgramBackend::compileAndLink(std::string_view vertex, std::string_view fragment,
                                                 std::uint32_t& program, std::uintptr_t& sync, std::string* error) {
    Impl::GLuint vs{}, fs{};
    if (!impl_->compileStage(GL_VERTEX_SHADER, vertex, vs, error)) return false;
    if (!impl_->compileStage(GL_FRAGMENT_SHADER, fragment, fs, error)) { impl_->DeleteShader(vs); return false; }
    const auto handle = impl_->CreateProgram();
    if (!handle) { impl_->DeleteShader(vs); impl_->DeleteShader(fs); if (error) *error = "glCreateProgram failed"; return false; }
    impl_->AttachShader(handle, vs); impl_->AttachShader(handle, fs);
    if (impl_->caps.programBinary) impl_->ProgramParameteri(handle, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, static_cast<Impl::GLint>(GL_TRUE));
    impl_->LinkProgram(handle); impl_->DeleteShader(vs); impl_->DeleteShader(fs);
    Impl::GLint linked{}; impl_->GetProgramiv(handle, GL_LINK_STATUS, &linked);
    if (linked != static_cast<Impl::GLint>(GL_TRUE)) { if (error) *error = impl_->programLog(handle); impl_->DeleteProgram(handle); return false; }
    if (!impl_->finishProgram(handle, sync, error)) return false;
    program = handle; return true;
}

bool NvidiaOpenGLProgramBackend::extractProgramBinary(std::uint32_t program, std::uint32_t& format,
                                                       std::vector<std::byte>& bytes, std::string* error) {
    if (!impl_->caps.programBinary) return false;
    Impl::GLint length{}; impl_->GetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
    if (length <= 0) { if (error) *error = "driver returned an empty program binary"; return false; }
    bytes.resize(static_cast<std::size_t>(length)); Impl::GLsizei written{}; Impl::GLenum binaryFormat{};
    impl_->GetProgramBinary(program, length, &written, &binaryFormat, bytes.data());
    if (written <= 0 || written > length) { bytes.clear(); if (error) *error = "glGetProgramBinary returned invalid byte count"; return false; }
    bytes.resize(static_cast<std::size_t>(written)); format = binaryFormat; return true;
}

bool NvidiaOpenGLProgramBackend::prepareProgramForRender(std::uintptr_t sync, std::string* error) {
    if (!sync) return true;
    if (!impl_->hooks.makeRenderContextCurrent || !impl_->hooks.makeRenderContextCurrent(error)) return false;
    const auto fence = reinterpret_cast<Impl::GLsync>(sync);
    impl_->WaitSync(fence, 0, GL_TIMEOUT_IGNORED); // server-side dependency; deliberately no glFinish
    impl_->DeleteSync(fence);
    if (impl_->hooks.doneRenderContextCurrent) impl_->hooks.doneRenderContextCurrent();
    return true;
}
void NvidiaOpenGLProgramBackend::discardSync(std::uintptr_t sync) noexcept {
    if (sync && impl_->DeleteSync) impl_->DeleteSync(reinterpret_cast<Impl::GLsync>(sync));
}
void NvidiaOpenGLProgramBackend::deleteProgram(std::uint32_t program) noexcept { if (program && impl_->DeleteProgram) impl_->DeleteProgram(program); }

bool configureNvidiaShaderDiskCache(std::string* error) {
#if defined(__linux__)
    const char* home = std::getenv("HOME");
    if (!home || !*home) { if (error) *error = "HOME is not set; NVIDIA disk cache path cannot be selected"; return false; }
    try {
        const auto path = std::filesystem::path(home) / ".cache" / "irrcry" / "nvidia-gl";
        std::filesystem::create_directories(path);
        if (!std::getenv("__GL_SHADER_DISK_CACHE")) setenv("__GL_SHADER_DISK_CACHE", "1", 0);
        if (!std::getenv("__GL_SHADER_DISK_CACHE_PATH")) setenv("__GL_SHADER_DISK_CACHE_PATH", path.c_str(), 0);
        return true;
    } catch (const std::exception& e) { if (error) *error = e.what(); return false; }
#else
    (void)error;
    return false; // NVIDIA driver cache is platform/driver managed elsewhere.
#endif
}

} // namespace irrcry::shader::nvidia
