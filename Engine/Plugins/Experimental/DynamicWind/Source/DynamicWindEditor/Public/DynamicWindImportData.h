// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DynamicWindSkeletalData.h"

#include "DynamicWindImportData.generated.h"

class USkeletalMesh;

USTRUCT(BlueprintType)
struct DYNAMICWINDEDITOR_API FDynamicWindJointImportData
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, Category = "Default")
	FName JointName;

	UPROPERTY(EditAnywhere, Category = "Default")
	int32 SimulationGroupIndex = 0;

	/** Optional PVE-authored structural segment data. Zero length means unavailable. */
	UPROPERTY(EditAnywhere, Category = "Default")
	float AuthoredSegmentLengthM = 0.0f;

	/** Ordered PVE effective-radius samples in meters, paired with distances along the segment. The
	 *  segment's start and end radii are the first and last entries, so they are not stored separately. */
	UPROPERTY(EditAnywhere, Category = "Default")
	TArray<float> AuthoredRadiusSamplesM;

	UPROPERTY(EditAnywhere, Category = "Default")
	TArray<float> AuthoredSampleDistancesM;
};

USTRUCT(BlueprintType)
struct DYNAMICWINDEDITOR_API FDynamicWindSkeletalImportData
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, Category = "SkeletalData")
	TArray<FDynamicWindJointImportData> Joints;

	UPROPERTY(EditAnywhere, Category = "SkeletalData")
	TArray<FDynamicWindSimulationGroupData> SimulationGroups;

	UPROPERTY(EditAnywhere, Category = "SkeletalData")
	bool bIsGroundCover = false;

	UPROPERTY(EditAnywhere, Category = "SkeletalData")
	float GustAttenuation = 0.0f;
};

namespace DynamicWind
{

/** Attempts to create dynamic wind asset user data for a skeletal mesh with the given import data */
DYNAMICWINDEDITOR_API UDynamicWindSkeletalData* ImportSkeletalData(
	USkeletalMesh& TargetSkeletalMesh,
	const FDynamicWindSkeletalImportData& ImportData
);

}
