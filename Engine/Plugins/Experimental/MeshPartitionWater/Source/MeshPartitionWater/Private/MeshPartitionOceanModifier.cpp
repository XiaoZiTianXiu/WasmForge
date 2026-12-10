// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshPartitionOceanModifier.h"

namespace UE::MeshPartition
{

TSharedPtr<const MeshPartition::IModifierBackgroundOp> UOceanModifier::CreateBackgroundOp(const MeshPartition::EBuildType InBuildType) const
{
	return nullptr;
}

} // namespace UE::MeshPartition
