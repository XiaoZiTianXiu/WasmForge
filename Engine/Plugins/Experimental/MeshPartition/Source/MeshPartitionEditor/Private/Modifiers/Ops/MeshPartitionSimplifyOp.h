// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MeshPartitionChannel.h"
#include "MeshPartitionModifierComponent.h"
#include "MeshPartitionSimplifyUtils.h"

namespace UE::MeshPartition
{

class FMegaMeshSimplifyBackgroundOp : public MeshPartition::IModifierBackgroundOp
{
public:
	FMegaMeshSimplifyBackgroundOp(const FName& InOperationName);
	~FMegaMeshSimplifyBackgroundOp() = default;

	// Generate a new random guid before submitting any code changes to the op
	static FGuid GetCodeVersionKey()
	{
		static FGuid VersionKey(TEXT("3a8c1d20-b9b4-49d6-9a8f-7c3f5c1d6a01"));
		return VersionKey;
	}

	FBox GlobalBounds;
	Geometry::FAxisAlignedBox3d LocalCoverage;
	FTransform ModifierToWorld;

	FMeshPartitionSimplifyCoreParams CoreParams;

	bool bUseDensityWeightChannel = false;
	MeshPartition::FChannelName DensityWeightChannelName;
	float RelativeDensity = 0.f;
	bool bUseWeightThreshold = false;
	float MinWeightThreshold = 0.f;

private:
	virtual void GetInstancesInBounds(const FBox& InBounds, TArray<FInstanceInfo>& OutInstanceInfos) const override;
	virtual void ApplyModifications(MeshPartition::FMeshView& InMeshView, const FTransform3d& InTransform,
		const FInstanceInfo& InInstanceDesc) const override;

	// Set to true whenever iterating on code changes to prevent any builds including this modifier being picked up by ddc
	// and poisoning the cache/generating lots of unused intermediate data.
	virtual bool DisableDDCWrite() const override { return false; }
};

} // namespace UE::MeshPartition
