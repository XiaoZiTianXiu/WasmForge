// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "gstests/Assertions.h"
#include "gstests/splicedata/genepool/TestPool.h"

#include "genesplicer/splicedata/genepool/SkinWeightPool.h"

namespace gs4 {

using TestSkinWeightPool = TestPool;

TEST_F(TestSkinWeightPool, JointIndices) {
    auto skinWeightsPool = SkinWeightPool{ConstArrayView<const dna::Reader*>{readers}, &memRes};
    const auto& indices = skinWeightsPool.getJointIndices();
    const auto& expectedIndices = canonical::expectedSWPoolJointIndices;
    assertSkinWeightPoolJointIndices(indices, expectedIndices);
}

TEST_F(TestSkinWeightPool, Weights) {
    auto skinWeightsPool = SkinWeightPool{ConstArrayView<const dna::Reader*>{readers}, &memRes};
    const auto& weights = skinWeightsPool.getWeights();
    const auto& expectedWeights = canonical::expectedSWPoolWeights;
    assertSkinWeightPoolValues(weights, expectedWeights);
}

}  // namespace gs4
