#pragma once
#include <string>
namespace irrcry::graphics::upscaling {
enum class AdaptiveCppSubmissionMode { LowLatencyDirect, BatchCached };
struct AdaptiveCppRuntimeConfig { AdaptiveCppSubmissionMode mode{AdaptiveCppSubmissionMode::LowLatencyDirect}; bool setOnlyWhenUnset{true}; };
/** Must be called before the first AdaptiveCpp/SYCL queue or device is constructed. */
bool configureAdaptiveCppRuntime(const AdaptiveCppRuntimeConfig& config,std::string* error=nullptr);
}
