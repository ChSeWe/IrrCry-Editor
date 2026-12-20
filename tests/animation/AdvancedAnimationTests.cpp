#include "runtime/AdvancedAnimation.h"

#include <cassert>
#include <array>
#include <cmath>
#include <iostream>

using namespace irrcry::runtime::animation;

int main() {
    Skeleton source{{
        {"root", -1, {0, 0, 0}, {}, {1, 1, 1}},
        {"foot", 0, {0, -1, 0}, {}, {1, 1, 1}}
    }};
    Skeleton target{{
        {"hips", -1, {0, 0, 0}, {}, {1, 1, 1}},
        {"ankle", 0, {0, -2, 0}, {}, {1, 1, 1}}
    }};
    assert(source.validate() && target.validate());
    Pose sourcePose{{
        {{1, 0, 0}, {}, {1, 1, 1}},
        {{0, -1.5f, 0}, {}, {1, 1, 1}}
    }};
    RetargetProfile profile{{
        {"root", "hips", 1.0f, 1.0f, true, true, false},
        {"foot", "ankle", 1.0f, 1.0f, true, true, false}
    }};
    Pose retargeted;
    assert(retargetPose(source, sourcePose, target, retargeted, profile));
    assert(retargeted.local.size() == 2);
    assert(std::abs(retargeted.local[0].translation.x - 1.0f) < 1e-5f);

    Pose blended;
    assert(blendPoses(sourcePose, retargeted, 0.5f, blended));
    assert(std::abs(blended.local[0].translation.x - 1.0f) < 1e-5f);

    RootMotionExtractor extractor;
    BoneTransform root;
    (void)extractor.extract(root);
    root.translation = {2, 0, 1};
    const auto motion = extractor.extract(root);
    assert(std::abs(motion.translation.x - 2.0f) < 1e-5f);
    assert(std::abs(motion.translation.z - 1.0f) < 1e-5f);

    std::array<irrcry::core::Vec3, 3> leg{{{0, 2, 0}, {0, 1, 0}, {0, 0, 0}}};
    assert(solveFootPlacement(leg, {0.5f, 0.1f, 0.0f}));
    const auto segment = leg[1] - leg[0];
    const float segmentLength = std::sqrt(segment.x * segment.x + segment.y * segment.y + segment.z * segment.z);
    assert(std::abs(segmentLength - 1.0f) < 1e-3f);

    std::cout << "Skeleton validation, pose retargeting/blending, root motion and FABRIK IK passed\n";
    return 0;
}
