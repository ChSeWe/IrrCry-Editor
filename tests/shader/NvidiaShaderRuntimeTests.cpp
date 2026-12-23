#include "shader_lang/NvidiaShaderRuntime.h"
#include "shader_lang/ShaderCompiler.h"

#include <cassert>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace irrcry::shader::nvidia;

struct FakeState final {
    std::atomic_int initialized{0};
    std::atomic_int compiled{0};
    std::atomic_int loaded{0};
    std::atomic_int extracted{0};
    std::atomic_int prepared{0};
    std::atomic_int deleted{0};
    std::atomic_int discardedSyncs{0};
    std::atomic_uint nextProgram{1};
    bool binarySupported{true};
    bool initSucceeds{true};
};

class FakeBackend final : public IProgramBackend {
public:
    explicit FakeBackend(std::shared_ptr<FakeState> state) : state_(std::move(state)) {}
    bool initializeWorkerContext(std::string* error) override {
        ++state_->initialized;
        if (!state_->initSucceeds && error) *error = "fake shared context failure";
        return state_->initSucceeds;
    }
    void shutdownWorkerContext() noexcept override {}
    DriverInfo driverInfo() const override { return {"NVIDIA Corporation", "GeForce GT 650M", "390.157"}; }
    Capabilities capabilities() const override { Capabilities c; c.openGl33OrNewer=true; c.programBinary=state_->binarySupported; c.syncObjects=true; c.nvidiaDriver=true; return c; }
    bool loadProgramBinary(std::uint32_t, const std::vector<std::byte>& bytes,
                           std::uint32_t& program, std::uintptr_t& sync, std::string* error) override {
        ++state_->loaded;
        if (bytes.size() != 3) { if (error) *error="bad fake binary"; return false; }
        program=state_->nextProgram++; sync=static_cast<std::uintptr_t>(100+program); return true;
    }
    bool compileAndLink(std::string_view vertex, std::string_view fragment,
                        std::uint32_t& program, std::uintptr_t& sync, std::string* error) override {
        ++state_->compiled;
        if (vertex.empty() || fragment.empty()) { if (error) *error="empty source"; return false; }
        program=state_->nextProgram++; sync=static_cast<std::uintptr_t>(100+program); return true;
    }
    bool extractProgramBinary(std::uint32_t, std::uint32_t& format,
                              std::vector<std::byte>& bytes, std::string*) override {
        ++state_->extracted; format=0xCAFE; bytes={std::byte{1},std::byte{2},std::byte{3}}; return true;
    }
    bool prepareProgramForRender(std::uintptr_t sync, std::string* error) override {
        if (!sync) { if (error) *error="missing sync"; return false; }
        ++state_->prepared; return true;
    }
    void discardSync(std::uintptr_t sync) noexcept override { if (sync) ++state_->discardedSyncs; }
    void deleteProgram(std::uint32_t program) noexcept override { if (program) ++state_->deleted; }
private:
    std::shared_ptr<FakeState> state_;
};

int main() {
    const auto cache = std::filesystem::temp_directory_path() / "irrcry-nvidia-shader-runtime-tests";
    std::error_code ec; std::filesystem::remove_all(cache, ec);
    const std::string vertex = "#version 330 core\nvoid main(){gl_Position=vec4(0.0);}";
    const std::string fragment = "#version 330 core\nout vec4 c; void main(){c=vec4(1.0);}";
    const auto targetShader = irrcry::shader::compile(
        "shader_type spatial; void fragment(){ ALBEDO=vec3(1.0); }",
        irrcry::shader::Target::KeplerGL33Nvidia);
    assert(targetShader.success && targetShader.target == irrcry::shader::Target::KeplerGL33Nvidia);
    assert(targetShader.vertexSource.find("#version 330 core") != std::string::npos);
    assert(std::string(irrcry::shader::targetName(targetShader.target)) == "nvidia_kepler_gl33");
    const auto key = NvidiaShaderRuntime::sourceKey(vertex, fragment);

    auto first = std::make_shared<FakeState>();
    {
        RuntimeOptions options; options.binaryCacheDirectory=cache; options.maxResidentPrograms=2;
        NvidiaShaderRuntime runtime(std::make_unique<FakeBackend>(first), options);
        auto a=runtime.compileAsync(vertex, fragment);
        auto b=runtime.compileAsync(vertex, fragment); // coalesced in-flight request
        const auto artifact=a.get(); const auto duplicate=b.get();
        assert(artifact.success && artifact.program != 0 && !artifact.loadedFromBinary);
        assert(duplicate.success && duplicate.key == key);
        assert(first->compiled == 1 && first->extracted == 1);
        assert(runtime.residentProgramCount() == 1);
        std::string error;
        assert(runtime.prepareForRender(artifact, &error));
        assert(runtime.prepareForRender(duplicate, &error)); // shared sync token: wait exactly once
        assert(first->prepared == 1);
        runtime.release(key);
        runtime.stop();
        assert(first->deleted == 1);
        assert(first->discardedSyncs == 0); // render-thread handoff consumed and deleted the fence
    }

    auto second = std::make_shared<FakeState>();
    {
        RuntimeOptions options; options.binaryCacheDirectory=cache;
        NvidiaShaderRuntime runtime(std::make_unique<FakeBackend>(second), options);
        const auto artifact=runtime.compileAsync(vertex, fragment).get();
        assert(artifact.success && artifact.loadedFromBinary);
        assert(second->loaded == 1 && second->compiled == 0);
    }

    auto noBinary = std::make_shared<FakeState>(); noBinary->binarySupported=false;
    {
        RuntimeOptions options; options.binaryCacheDirectory=cache / "no-binary";
        NvidiaShaderRuntime runtime(std::make_unique<FakeBackend>(noBinary), options);
        const auto artifact=runtime.compileAsync(vertex, fragment).get();
        assert(artifact.success && !artifact.capabilities.programBinary && !artifact.binaryCached);
        assert(noBinary->compiled == 1 && noBinary->extracted == 0);
    }

    auto limited = std::make_shared<FakeState>();
    {
        RuntimeOptions options; options.binaryCacheDirectory=cache / "limit"; options.maxResidentPrograms=1;
        NvidiaShaderRuntime runtime(std::make_unique<FakeBackend>(limited), options);
        assert(runtime.compileAsync(vertex, fragment).get().success);
        const auto rejected=runtime.compileAsync(vertex + "//different", fragment).get();
        assert(!rejected.success && rejected.diagnostics.find("resident shader program limit") != std::string::npos);
    }

    auto unavailable = std::make_shared<FakeState>(); unavailable->initSucceeds=false;
    {
        RuntimeOptions options; options.binaryCacheDirectory=cache / "init-failure";
        NvidiaShaderRuntime runtime(std::make_unique<FakeBackend>(unavailable), options);
        const auto rejected=runtime.compileAsync(vertex, fragment).get();
        assert(!rejected.success && rejected.diagnostics.find("fake shared context failure") != std::string::npos);
    }

    std::filesystem::remove_all(cache, ec);
    return 0;
}
