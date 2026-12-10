// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "gstests/Assertions.h"
#include "gstests/splicedata/genepool/TestPool.h"

#include "genesplicer/splicedata/genepool/NeutralMeshPool.h"

namespace gs4 {

using TestNeutralMeshPool = TestPool;

TEST_F(TestNeutralMeshPool, Values) {
    auto neutralMeshPool = NeutralMeshPool{arch.get(), ConstArrayView<const dna::Reader*>{readers}, &memRes};
    auto data = neutralMeshPool.getData();
    const auto& expectedData = canonical::expectedNeutralMeshPoolValues;
    assertNeutralMeshPoolData(data, expectedData);
}

}  // namespace gs4
