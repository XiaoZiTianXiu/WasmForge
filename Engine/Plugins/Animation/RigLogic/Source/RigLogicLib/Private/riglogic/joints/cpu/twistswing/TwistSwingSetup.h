// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"

namespace rl4 {

struct TwistSwingSetup {
    dna::TwistAxis twistTwistAxis;
    Vector<float> twistBlendWeights;
    Vector<std::uint16_t> twistOutputIndices;
    Vector<std::uint16_t> twistInputIndices;
    dna::TwistAxis swingTwistAxis;
    Vector<float> swingBlendWeights;
    Vector<std::uint16_t> swingOutputIndices;
    Vector<std::uint16_t> swingInputIndices;

    explicit TwistSwingSetup(MemoryResource* memRes) :
        twistTwistAxis{},
        twistBlendWeights{memRes},
        twistOutputIndices{memRes},
        twistInputIndices{memRes},
        swingTwistAxis{},
        swingBlendWeights{memRes},
        swingOutputIndices{memRes},
        swingInputIndices{memRes} {
    }

    template<class Archive>
    void serialize(Archive& archive) {
        archive(twistTwistAxis);
        archive(twistBlendWeights);
        archive(twistOutputIndices);
        archive(twistInputIndices);
        archive(swingTwistAxis);
        archive(swingBlendWeights);
        archive(swingOutputIndices);
        archive(swingInputIndices);
    }
};

}  // namespace rl4
