// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BodySetupEnums.h"
#include "PhysicsAssetUtils.h"
#include "PhysicsAssetCreateBodyOptions.generated.h"

/**
 * Blueprint-exposed options for creating physics bodies on a PhysicsAsset.
 * Mirrors the internal FPhysAssetCreateParams with BlueprintType support.
 */
USTRUCT(BlueprintType)
struct FPhysicsAssetCreateBodyOptions
{
	GENERATED_BODY()

	FPhysicsAssetCreateBodyOptions()
		: GeomType(EFG_Sphyl)
		, bCreateConstraints(true)
		, bAutoOrientToBone(true)
		, MinBoneSize(20.0f)
		, AngularConstraintMode(ACM_Limited)
		, HullCount(4)
		, MaxHullVerts(16)
		, LevelSetResolution(8)
	{ }

	/** The geometry type that should be used when creating bodies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	TEnumAsByte<EPhysAssetFitGeomType> GeomType;

	/** Whether to create constraints between adjacent created bodies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	bool bCreateConstraints;

	/** Whether to automatically orient the created bodies to their corresponding bones. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	bool bAutoOrientToBone;

	/** Bones that are shorter than this value will be ignored for body creation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	float MinBoneSize;

	/** The type of angular constraint to create between bodies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	TEnumAsByte<EAngularConstraintMotion> AngularConstraintMode;

	/** When creating multiple convex hulls, the maximum number that will be created. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	int32 HullCount;

	/** When creating convex hulls, the maximum verts that should be created. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	int32 MaxHullVerts;

	/** When creating level sets, the grid resolution to use. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Options)
	int32 LevelSetResolution;

	/** Convert to the internal FPhysAssetCreateParams used by FPhysicsAssetUtils. */
	FPhysAssetCreateParams ToInternal() const
	{
		FPhysAssetCreateParams Params;
		Params.GeomType = GeomType;
		Params.bCreateConstraints = bCreateConstraints;
		Params.bAutoOrientToBone = bAutoOrientToBone;
		Params.MinBoneSize = FMath::Max(MinBoneSize, 0.0f);
		Params.AngularConstraintMode = AngularConstraintMode;
		Params.HullCount = FMath::Max(HullCount, 0);
		Params.MaxHullVerts = FMath::Max(MaxHullVerts, 0);
		Params.LevelSetResolution = FMath::Max(LevelSetResolution, 1);
		return Params;
	}
};
