// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <raf/RegionAffiliationStreamWriter.h>

namespace raf {

VertexRegionAffiliationWriter::~VertexRegionAffiliationWriter() = default;
JointRegionAffiliationWriter::~JointRegionAffiliationWriter() = default;
RegionAffiliationWriter::~RegionAffiliationWriter() = default;
RegionAffiliationStreamWriter::~RegionAffiliationStreamWriter() = default;

const sc::StatusCode RegionAffiliationStreamWriter::IOError{1017, "%s"};

}  // namespace raf
