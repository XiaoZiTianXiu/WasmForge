// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "gstests/Assertions.h"
#include "gstests/splicedata/genepool/TestPool.h"

#include "genesplicer/splicedata/genepool/JointBehaviorPool.h"

namespace gs4 {

using TestJointBehaviorPool = TestPool;

TEST_F(TestJointBehaviorPool, InputIndices) {
    auto jointBehaviorPool = JointBehaviorPool{arch.get(), ConstArrayView<const dna::Reader*>{readers}, &memRes};
    const auto& expectedInputIndices = canonical::expectedJBPoolInputIndices;
    const auto& actualInputIndices = jointBehaviorPool.getInputIndices();
    assertJointBehaviorPoolIndices(actualInputIndices, expectedInputIndices);
}

TEST_F(TestJointBehaviorPool, OutputIndices) {
    auto jointBehaviorPool = JointBehaviorPool{arch.get(), ConstArrayView<const dna::Reader*>{readers}, &memRes};
    const auto& expectedOutputIndices = canonical::expectedJBPoolOutputIndices;
    const auto& actualOutputIndices = jointBehaviorPool.getOutputIndices();
    assertJointBehaviorPoolIndices(actualOutputIndices, expectedOutputIndices);
}

TEST_F(TestJointBehaviorPool, LODs) {
    auto jointBehaviorPool = JointBehaviorPool{arch.get(), ConstArrayView<const dna::Reader*>{readers}, &memRes};
    const auto& expectedLODs = canonical::expectedJBPoolLODs;
    const auto& actualLODs = jointBehaviorPool.getLODs();
    assertJointBehaviorPoolIndices(actualLODs, expectedLODs);
}

TEST_F(TestJointBehaviorPool, Blocks) {
    auto jointBehaviorPool = JointBehaviorPool{arch.get(), ConstArrayView<const dna::Reader*>{readers}, &memRes};
    const auto& expectedJointBehaviorValues = canonical::expectedJBPoolBlock;
    auto actualJointBehaviorValues = jointBehaviorPool.getJointValues();
    assertJointBehaviorValues(actualJointBehaviorValues, expectedJointBehaviorValues);
}

}  // namespace gs4
