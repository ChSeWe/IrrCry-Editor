#include "graphics/upscaling/ZcrSfpPipeline.h"
#include <limits>
#include <utility>

namespace irrcry::graphics::upscaling {
ZcrSfpPipeline::ZcrSfpPipeline(OpenGlBufferApi gl,IGlSyclKernelInteropAdapter& a,ZcrSfpCallbacks cb)
    :ring_(gl,a,3,PboTarget::PixelUnpack),adapter_(a),callbacks_(std::move(cb)){}
bool ZcrSfpPipeline::initialize(std::size_t bytes,std::string* error){if(initialized_){if(error)*error="ZCR-SFP pipeline already initialized";return false;}if(!ring_.initialize(bytes,error))return false;frameForSlot_.fill(0);hasFrame_.fill(false);initialized_=true;return true;}
ZcrSfpFrameResult ZcrSfpPipeline::processFrame(std::uint64_t frame,std::uint64_t fence,const TemporalDispatchParams& params){
    ZcrSfpFrameResult result;if(!initialized_)return result;
    // Present two frames behind before a reusable slot can be acquired again.
    if(frame>=2){const auto wanted=frame-2;int slot=-1;for(unsigned i=0;i<3;++i)if(hasFrame_[i]&&frameForSlot_[i]==wanted){slot=static_cast<int>(i);break;}
        if(slot>=0&&ring_.ready(static_cast<unsigned>(slot))){if(callbacks_.presentUpscaled)callbacks_.presentUpscaled(ring_.buffer(static_cast<unsigned>(slot)),wanted);result.upscaledDisplayed=true;result.displayedSlot=slot;hasFrame_[static_cast<unsigned>(slot)]=false;}
        else{if(callbacks_.presentOpenGlFallback)callbacks_.presentOpenGlFallback(wanted);result.fallbackDisplayed=true;}}
    if(fence!=0){unsigned slot{};if(ring_.acquireForCompute(fence,slot)){
        std::string error;const bool submitted=adapter_.enqueueTemporalUpscale(slot,params,&error);
        if(submitted&&ring_.releaseCompute(slot)){frameForSlot_[slot]=frame;hasFrame_[slot]=true;result.computeSubmitted=true;result.submittedSlot=static_cast<int>(slot);}
        else{(void)ring_.releaseCompute(slot);hasFrame_[slot]=false;}
    }}
    return result;
}
void ZcrSfpPipeline::shutdown() noexcept {ring_.shutdown();hasFrame_.fill(false);initialized_=false;}
std::uint32_t ZcrSfpPipeline::buffer(unsigned slot) const noexcept{return ring_.buffer(slot);}
}
