// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "UObject/NameTypes.h"

#include "IKRetargetSettings.generated.h"

class UPrimitiveComponent;

// which skeleton are we referring to?
UENUM(BlueprintType)
enum class ERetargetSourceOrTarget : uint8
{
	// the SOURCE skeleton (to copy FROM)
	Source,
	// the TARGET skeleton (to copy TO)
	Target,
};

UENUM()
enum class EBasicAxis
{
	X,
	Y,
	Z,
	NegX,
	NegY,
	NegZ
};

/** Where the quality tier that ops are gated by (see Min Tier / Max Tier on each op) comes from.
 * A quality tier of 0 is the highest quality, like LOD 0, and higher numbers are cheaper. */
UENUM(BlueprintType)
enum class EIKRetargetQualitySource : uint8
{
	/** The quality tier is found from the LOD of the mesh being retargeted (see Quality Tiers). */
	LevelOfDetail,
	/** The quality tier is the scalability tier, set by the a.IKRetarget.ScalabilityTier cvar. */
	ScalabilityTier,
	/** The worse quality (higher number) of the LOD and scalability tiers. */
	WorseQualityOfBoth,
	/** The better quality (lower number) of the LOD and scalability tiers. */
	BetterQualityOfBoth
};

/** Defines a quality tier: which LODs it covers. The position of the tier in the list is its tier number (0 = highest quality). */
USTRUCT(BlueprintType)
struct FIKRetargetQualityTier
{
	GENERATED_BODY()

	/** A name that says what this tier means (ie "Full", "Reduced"). Only used for display. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Quality)
	FName Name;

	/** The highest LOD this tier is used for, starting after the previous tier's Max LOD. For example with Max LODs of 0, 2 the first tier covers LOD 0 and the second covers LOD 1 and 2.
	 * Max LOD must rise with each tier. A value of -1 means no limit: the tier covers all the remaining LODs, so it should be the last tier.
	 * The last tier always covers all the remaining LODs, so its Max LOD is not used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Quality, meta = (ClampMin = "-1"))
	int32 MaxLOD = 0;
};

/** Determines the single quality tier (0 = highest quality) that ops are gated by from the mesh LOD and/or the scalability tier. */
USTRUCT(BlueprintType)
struct FIKRetargetQualitySettings
{
	GENERATED_BODY()

	/** Whether the quality tier follows the mesh LOD, the scalability tier, or the worse / better quality of the two.
	 * With Level Of Detail (the default) the scalability tier is ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Quality)
	EIKRetargetQualitySource Source = EIKRetargetQualitySource::LevelOfDetail;

	/** The quality tiers, from highest quality (tier 0) to lowest. Each one covers a range of LODs, and a tier set by the a.IKRetarget.ScalabilityTier cvar selects one directly.
	 * If empty, the tier is the LOD itself. A scalability tier past the last one uses the last. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Quality, meta = (TitleProperty = "{Name} (up to LOD {MaxLOD})"))
	TArray<FIKRetargetQualityTier> QualityTiers;
};

#if WITH_EDITOR
enum class ERetargetSelectionType : uint8
{
	NONE,
	BONE,
	CHAIN,
	MESH,
	ROOT,
	OP
};

struct FIKRetargetDebugDrawState
{
	// state of all things you can select in the retarget editor viewport

	// what type of objects was last selected?
	ERetargetSelectionType LastSelectedType = ERetargetSelectionType::NONE;
	// BONE
	bool bIsRootSelected = false;
	TMap<ERetargetSourceOrTarget, TArray<FName>> SelectedBoneNames;
	// CHAINS
	TArray<FName> SelectedChains;
	// MESH
	UPrimitiveComponent* SelectedMesh = nullptr;
	// GOALS
	TArray<FName> SelectedGoals;
	// OPS
	FName LastSelectedOpName;

	// common viewport drawing color palette for selected things
	static FLinearColor Muted;
	static FLinearColor SourceColor; 
	static FLinearColor GoalColor;
	static FLinearColor MainColor;
	static FLinearColor NonSelected;
};
#endif

