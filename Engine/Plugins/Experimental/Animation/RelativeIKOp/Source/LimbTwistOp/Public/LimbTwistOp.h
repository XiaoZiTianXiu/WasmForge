// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Math/Quat.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargetOps.h"

#include "LimbTwistOp.generated.h"

#define UE_API LIMBTWISTOP_API

#define LOCTEXT_NAMESPACE "LimbTwistOp"

struct FResolvedBoneChain;

// ------------------------------------------------------------------------------------------------
// Internal Helpers (not serialized)
// ------------------------------------------------------------------------------------------------

/** Represents a single limb section between two consecutive chain bones (e.g., lowerarm to hand).
 * Caches all twist bone data for both source and target sides. */
struct FTwistSection
{
	// section endpoint bone indices in their respective skeletons
	int32 SourceParentIdx = INDEX_NONE;
	int32 SourceChildIdx = INDEX_NONE;
	int32 TargetParentIdx = INDEX_NONE;
	int32 TargetChildIdx = INDEX_NONE;

	// twist axis in parent bone's local space (from ref pose, pointing along the limb)
	FVector SourceTwistAxisLocal = FVector::ZeroVector;
	FVector TargetTwistAxisLocal = FVector::ZeroVector;

	// ref pose section length (for parametric normalization)
	double SourceRefSectionLength = 0.0;
	double TargetRefSectionLength = 0.0;

	// source twist bones (sorted by parametric position along section)
	TArray<int32> SourceBoneIndices;
	TArray<int32> SourceBoneParentIndices; // cached parent index per source twist bone
	TArray<double> SourceParams; // 0.0 (at parent) to 1.0 (at child)
	TArray<FQuat> SourceRefLocalRotations;

	// target twist bones (sorted by parametric position along section)
	TArray<int32> TargetBoneIndices;
	TArray<double> TargetParams;
	TArray<FQuat> TargetRefLocalRotations;
	TArray<FVector> TargetPerpOffsetsLocal; // perpendicular offset from section axis, in parent local space

	// cached ref pose relative rotation: Inverse(RefParent) * RefChild
	FQuat TargetRefRelativeRot = FQuat::Identity;
	FQuat SourceRefRelativeRot = FQuat::Identity;

	// quaternion-space section twist (avoids atan2 angle discontinuity)
	// populated per-frame in Step 2, consumed in Step 4
	FQuat TargetSectionTwistQuat = FQuat::Identity;

	// Per-section twist weight at the section endpoints. Applied weight at a given parametric
	// position Param is Lerp(WeightAtParent, WeightAtChild, Param). Set by Initialize based on
	// chain-position heuristic (see comment in Initialize). The endpoint representation leaves
	// room for a future chain-level weighting-mode enum (Tent / FadeFromRoot / FadeFromTip /
	// Uniform / Custom) where the section endpoints become a derived view of the chain mode.
	double WeightAtParent = 0.0;
	double WeightAtChild = 1.0;

	// frame-to-frame angle unwrapping state (source twist bones only)
	TArray<double> PreviousSourceTwistAngles; // per source twist bone
	bool bUnwrapInitialized = false;

	bool HasTargetTwistBones() const { return !TargetBoneIndices.IsEmpty(); }
	bool HasSourceTwistBones() const { return !SourceBoneIndices.IsEmpty(); }
};

/** Per-chain handler that manages all twist sections within a mapped chain pair. */
struct FTwistChainHandler
{
	const struct FRetargetTwistChainSettings* Settings = nullptr;
	const FResolvedBoneChain* SourceBoneChain = nullptr;
	const FResolvedBoneChain* TargetBoneChain = nullptr;
	TArray<FTwistSection> Sections;

	/** Discover twist bones and cache section data. */
	bool Initialize(
		const FRetargetTwistChainSettings* InSettings,
		const FResolvedBoneChain& InSourceChain,
		const FResolvedBoneChain& InTargetChain,
		const FRetargetSkeleton& InSourceSkeleton,
		const FRetargetSkeleton& InTargetSkeleton,
		const FString& InNameFilter,
		FIKRigLogger& InLog);

	/** Run the twist distribution algorithm for all sections in this chain. */
	void DistributeTwist(
		const TArray<FTransform>& InSourceGlobalPose,
		const FRetargetSkeleton& InSourceSkeleton,
		const FRetargetSkeleton& InTargetSkeleton,
		TArray<FTransform>& OutTargetGlobalPose,
		double InGlobalAlpha);

	/** Reset unwrapping state on all sections (called on playback reset). */
	void ResetUnwrapState();

private:

	/** Build the section at InTargetSectionIdx (an index into InTargetChain's consecutive-pair
	 * iteration). Returns false if the target side has no twist bones for this section. */
	static bool BuildSection(
		int32 InTargetSectionIdx,
		const FResolvedBoneChain& InSourceChain,
		const FResolvedBoneChain& InTargetChain,
		const FRetargetSkeleton& InSourceSkeleton,
		const FRetargetSkeleton& InTargetSkeleton,
		const FString& InNameFilter,
		FTwistSection& OutSection);

	/** Discover twist bones that are children of InParentBoneIdx, not in any chain, matching name filter. */
	static void DiscoverTwistBones(
		int32 InParentBoneIdx,
		const FRetargetSkeleton& InSkeleton,
		const FResolvedBoneChain& InOwningChain,
		const FString& InNameFilter,
		TArray<int32>& OutBoneIndices,
		TArray<double>& OutParams,
		double InSectionLength,
		const FVector& InSectionDirWorld,
		const FVector& InParentPosWorld);

	/** Compute the ref-pose local rotation of a bone via direct quat math (avoids the full
	 * GetRelativeTransform's translation/scale work). */
	static FQuat ComputeRefLocalRot(int32 InBoneIdx, int32 InParentIdx, const TArray<FTransform>& InRetargetPose);

	/** Step 1: extract per-source-bone twist angles for one section, with frame-to-frame
	 * angle unwrapping. Mutates InOutSection.PreviousSourceTwistAngles and bUnwrapInitialized. */
	static void ExtractSourceTwistCurve(
		FTwistSection& InOutSection,
		const TArray<FTransform>& InSourceGlobalPose,
		TArray<double, TInlineAllocator<4>>& OutAngles);

	/** Step 4: apply twist to each target twist bone in one section.
	 * InEffectiveBlendToSource is the per-chain BlendToSource already adjusted for empty source
	 * (set to 0 by the caller when the section has no source twist bones — drives empty-source-
	 * falls-back-to-Computed). */
	static void ApplyTwistToTargetBones(
		const FTwistSection& InSection,
		const FRetargetSkeleton& InTargetSkeleton,
		TConstArrayView<double> InSourceTwistAngles,
		const FQuat& InCorrectionQuat,
		double InEffectiveAlpha,
		double InEffectiveBlendToSource,
		TArray<FTransform>& OutTargetGlobalPose);

	/** Linearly interpolate the source twist curve at a given parametric position.
	 * bParentOrigin changes extrapolation: hold near parent, ramp to 0 near child. */
	static double InterpolateSourceCurve(
		TConstArrayView<double> InSourceAngles,
		const TArray<double>& InSourceParams,
		double InTargetParam,
		bool bParentOrigin = false);

	/** Unwrap an angle relative to the previous frame to handle >180 degree continuity. */
	static double UnwrapAngle(double InNewAngle, double InPreviousAngle);
};

// ------------------------------------------------------------------------------------------------
// Debug Drawing
// ------------------------------------------------------------------------------------------------

#if WITH_EDITOR

/** Per-twist-bone debug snapshot captured during Run(). */
struct FTwistDebugBone
{
	FVector Position = FVector::ZeroVector;		// world position of the twist bone (after twist op)
	FVector RefPosition = FVector::ZeroVector;	// position before twist op (FK-retargeted position)
	double TwistAngleDeg = 0.0;				// final applied twist in degrees
	double Param = 0.0;						// parametric position along section (0-1)
};

/** Per-section debug snapshot. */
struct FTwistDebugSection
{
	FVector ParentPos = FVector::ZeroVector;	// section start (chain bone world pos)
	FVector ChildPos = FVector::ZeroVector;		// section end (chain bone world pos)
	FVector TwistAxis = FVector::ZeroVector;	// section direction (world space, normalized)
	TArray<FTwistDebugBone> TwistBones;
	bool bEnabled = false;
};

/** All debug data for the op, cached each frame during Run(). */
struct FTwistDebugDrawInfo
{
	TArray<FTwistDebugSection> Sections;
	bool bValid = false;
};

#endif // WITH_EDITOR

// ------------------------------------------------------------------------------------------------
// Settings
// ------------------------------------------------------------------------------------------------

/** Per-chain twist distribution settings. */
USTRUCT(BlueprintType)
struct FRetargetTwistChainSettings
{
	GENERATED_BODY()

	FRetargetTwistChainSettings() = default;
	FRetargetTwistChainSettings(FName InTargetChainName) : TargetChainName(InTargetChainName) {}

	/** The name of the target chain to distribute twist on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Setup", meta=(ReinitializeOnEdit, NotOverrideable))
	FName TargetChainName;

	/** Enable twist distribution on this chain. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twist Distribution", meta=(ReinitializeOnEdit))
	bool bEnableTwist = false;

	/** Blend between Computed twist (derived from chain bone endpoints) and From-Source twist
	 * (transferred parametrically from source twist bone animation).
	 * 0 = fully Computed (no source twist bones used).
	 * 1 = fully From Source (best for preserving artistic intent and >180 degree rotations).
	 * Intermediate values mix the two. Falls back to Computed when source has no twist bones in a section. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twist Distribution", meta = (EditCondition = "bEnableTwist", UIMin = "0.0", UIMax = "1.0", ClampMin = "0.0", ClampMax = "1.0"))
	double BlendToSource = 0.75;

	/** Range 0 to 1. Blends the strength of twist distribution on this chain.
	 * At 0, twist bones remain at their reference pose.
	 * At 1, full twist distribution is applied. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twist Distribution", meta = (EditCondition = "bEnableTwist", UIMin = "0.0", UIMax = "1.0", ClampMin = "0.0", ClampMax = "1.0"))
	double TwistAlpha = 1.0;

	UE_API bool operator==(const FRetargetTwistChainSettings& Other) const;
	FName GetName() const { return TargetChainName; }
	void SetName(const FName InName) { TargetChainName = InName; }
};

/** Settings for the Twist Chains retarget op. */
USTRUCT(BlueprintType, meta = (DisplayName = "Twist Chain Settings"))
struct FIKRetargetLimbTwistOpSettings : public FIKRetargetOpSettingsBase
{
	GENERATED_BODY()

	/** The target IK Rig asset that contains the bone chains. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IK Rig Asset", meta=(ReinitializeOnEdit))
	TObjectPtr<const UIKRigDefinition> IKRigAsset = nullptr;

	/** Per-chain twist distribution settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Chains", meta=(ReinitializeOnEdit, TitleProperty="TargetChainName"))
	TArray<FRetargetTwistChainSettings> ChainsToTwist;

	/** Substring filter for discovering twist bones. Only non-chain children of chain bones
	 * whose name contains this string (case-insensitive) are treated as twist bones.
	 * Set to empty to treat ALL non-chain children as twist bones. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Twist Bone Discovery", meta=(ReinitializeOnEdit))
	FString TwistBoneNameFilter = TEXT("twist");

	/** Range 0 to 1. Global blend weight for the entire op. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Op Settings",
		meta = (UIMin = "0.0", UIMax = "1.0", ClampMin = "0.0", ClampMax = "1.0"))
	double Alpha = 1.0;

	/** Thickness of debug draw lines in the viewport. */
	UPROPERTY(EditAnywhere, Category = Debug, meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "5.0"))
	double DebugDrawThickness = 0.2;

	/** Scale of debug draw points and arcs in the viewport. */
	UPROPERTY(EditAnywhere, Category = Debug, meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "20.0"))
	double DebugDrawSize = 3.0;

	/** Draw section axis lines and endpoint markers. */
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bDrawSectionAxes = true;

	/** Draw twist bone positions and perpendicular offset lines. */
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bDrawTwistBones = true;

	/** Draw twist angle arcs and zero-reference spokes. */
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bDrawTwistArcs = true;

	/** Draw translation displacement lines showing how twist bones moved from their FK position. */
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bDrawTranslation = true;

	UE_API virtual const UClass* GetControllerType() const override;

	UE_API virtual void CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom) override;

	friend struct FIKRetargetLimbTwistOp;
};

// ------------------------------------------------------------------------------------------------
// Op
// ------------------------------------------------------------------------------------------------

/** Distributes twist animation to twist bones (e.g., lowerarm_twist_01) during retargeting.
 *
 * Twist bones are non-chain children of limb bones that smooth mesh deformation along limb sections.
 * Without this op, twist bones remain at their reference pose after FK retargeting.
 *
 * The op discovers twist bones by name filter, computes their parametric position along each
 * limb section, and transfers twist from the source skeleton's twist bones (or computes it
 * from chain endpoints). It also repositions twist bones along the section axis to handle
 * differences in limb length/stretch.
 *
 * Place this op in the stack AFTER FK Chains. */
USTRUCT(BlueprintType, meta = (DisplayName = "Twist Chains"))
struct FIKRetargetLimbTwistOp : public FIKRetargetOpBase
{
	GENERATED_BODY()

	UE_API virtual bool Initialize(
		const FIKRetargetProcessor& InProcessor,
		const FRetargetSkeleton& InSourceSkeleton,
		const FTargetSkeleton& InTargetSkeleton,
		const FIKRetargetOpBase* InParentOp,
		FIKRigLogger& InLog) override;

	UE_API virtual void Run(
		FIKRetargetProcessor& InProcessor,
		const double InDeltaTime,
		const TArray<FTransform>& InSourceGlobalPose,
		TArray<FTransform>& OutTargetGlobalPose) override;

	UE_API virtual void OnPlaybackReset() override;

	UE_API virtual void OnAddedToStack(const UIKRetargeter* InRetargetAsset, const FIKRetargetOpBase* InParentOp) override;

	UE_API virtual void OnAssignIKRig(
		const ERetargetSourceOrTarget SourceOrTarget,
		const UIKRigDefinition* InIKRig,
		const FIKRetargetOpBase* InParentOp) override;

	UE_API virtual FIKRetargetOpSettingsBase* GetSettings() override;
	UE_API virtual const UScriptStruct* GetSettingsType() const override;
	UE_API virtual const UScriptStruct* GetType() const override;
	UE_API virtual const UIKRigDefinition* GetCustomTargetIKRig() const override;
	UE_API virtual FRetargetChainMapping* GetChainMapping() override;
	UE_API virtual void OnTargetChainRenamed(const FName InOldChainName, const FName InNewChainName) override;
	UE_API virtual void OnReinitPropertyEdited(const FPropertyChangedEvent* InPropertyChangedEvent) override;

#if WITH_EDITOR
	UE_API virtual FText GetWarningMessage() const override;
	UE_API virtual void ResetChainSettingsToDefault(const FName& InChainName) override;
	UE_API virtual bool AreChainSettingsAtDefault(const FName& InChainName) override;
	UE_API virtual uint8* GetChainSettingsMemory(const FName InChainName) override;
	UE_API virtual void GetOverrideableProperties(TSharedPtr<FRetargetPropertyOverrideNode>& OutRootNode) const override;

	virtual void DebugDraw(
		FPrimitiveDrawInterface* InPDI,
		const FTransform& InSourceTransform,
		const FTransform& InTargetTransform,
		const double InComponentScale,
		const FIKRetargetDebugDrawState& InEditorState) const override;
	virtual bool HasDebugDrawing() override { return true; }
#endif

	UPROPERTY()
	FIKRetargetLimbTwistOpSettings Settings;

	UPROPERTY()
	FRetargetChainMapping ChainMapping;

private:

	void ApplyIKRigs(const UIKRigDefinition* InSourceIKRig, const UIKRigDefinition* InTargetIKRig);

	TArray<FTwistChainHandler> ChainHandlers;

#if WITH_EDITOR
	FTwistDebugDrawInfo DebugDrawInfo;
#endif
};

// ------------------------------------------------------------------------------------------------
// Controller (Blueprint/Python API)
// ------------------------------------------------------------------------------------------------

UCLASS(MinimalAPI, BlueprintType)
class UIKRetargetLimbTwistController : public UIKRetargetOpControllerBase
{
	GENERATED_BODY()

public:

	/** Get the current op settings. */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API FIKRetargetLimbTwistOpSettings GetSettings();

	/** Set the op settings. */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API void SetSettings(FIKRetargetLimbTwistOpSettings InSettings);
};

#undef LOCTEXT_NAMESPACE

#undef UE_API
