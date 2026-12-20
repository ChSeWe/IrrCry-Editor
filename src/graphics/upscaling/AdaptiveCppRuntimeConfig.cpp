#include "graphics/upscaling/AdaptiveCppRuntimeConfig.h"
#include <cstdlib>
#include <mutex>
#ifdef _WIN32
#include <stdlib.h>
#endif
namespace irrcry::graphics::upscaling { namespace {
std::mutex g_mutex;bool g_configured=false;
bool setEnv(const char* key,const char* value,bool overwrite){
#ifdef _WIN32
    if(!overwrite&&std::getenv(key))return true;return _putenv_s(key,value)==0;
#else
    return ::setenv(key,value,overwrite?1:0)==0;
#endif
}
}
bool configureAdaptiveCppRuntime(const AdaptiveCppRuntimeConfig& c,std::string* error){std::lock_guard lock(g_mutex);if(g_configured)return true;const char* scheduler=c.mode==AdaptiveCppSubmissionMode::LowLatencyDirect?"direct":"unbound";if(!setEnv("ACPP_RT_SCHEDULER",scheduler,!c.setOnlyWhenUnset)){if(error)*error="failed to configure ACPP_RT_SCHEDULER";return false;}g_configured=true;return true;}
}
