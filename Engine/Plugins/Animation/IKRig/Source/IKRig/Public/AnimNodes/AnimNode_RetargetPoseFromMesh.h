// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimNode_CustomProperty.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"

#include "AnimNode_RetargetPoseFromMesh.generated.h"

#define UE_API IKRIG_API

DECLARE_CYCLE_STAT(TEXT("IK Retarget"), STAT_IKRetarget, STATGROUP_Anim);

UENUM(BlueprintType)
enum class ERetargetSourceMode : uint8
{
	ParentSkeletalMeshComponent,
	CustomSkeletalMeshComponent,
	SourcePosePin
};

USTRUCT(BlueprintInternalUseOnly)
struct FAnimNode_RetargetPoseFromMesh : public FAnimNode_CustomProperty
{
	GENERATED_BODY()
	
	// Input pose to be modified by the retargeter when using "Source Pose Pin" mode as the Input Pose Mode.
	UPROPERTY(EditAnywhere, Category = Links)
	FPoseLink Source;
	
	// Specify where to get the source pose to retarget from. Can be from the anim graph, or a different skeletal mesh component.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta=(NeverAsPin))
	ERetargetSourceMode RetargetFrom = ERetargetSourceMode::ParentSkeletalMeshComponent;

	// The Skeletal Mesh Component to retarget animation from. Assumed to be animated and tick BEFORE this anim instance.
	UPROPERTY(BlueprintReadWrite, transient, Category = Settings, meta=(PinShownByDefault))
	TWeakObjectPtr<USkeletalMeshComponent> SourceMeshComponent = nullptr;
	
	// Retarget asset to use. Must define a Source and Target IK Rig compatible with the SourceMeshComponent and current anim instance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta=(PinHiddenByDefault))
	TObjectPtr<UIKRetargeter> IKRetargeterAsset = nullptr;

	// Connect a custom retarget profile to modify the retargeter's settings at runtime.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta=(PinHiddenByDefault))
	FRetargetProfile CustomRetargetProfile;

	// If true, will use the custom list of named override sets to apply. These are stored in the retarget asset.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta=(PinHiddenByDefault))
	bool bUseCustomOverrideSets = false;

	/** Apply one or more override sets stored in the retarget asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Settings, meta=(EditCondition="bUseCustomOverrideSets", PinHiddenByDefault))
	TArray<FName> OverrideSetsToApply;
	
	// Max LOD that this node is allowed to run.
	// For example if you have MaxLOD at 2, it will run until LOD 2 (based on 0 index) when the component LOD becomes 3, it will stop update/evaluate
	// A value of -1 forces the node to execute at all LOD levels.
	// NOTE: previously named LODThreshold. Saved values are upgraded by a property redirect (see DefaultIKRig.ini).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Performance, meta = (DisplayName = "Max LOD"))
	int32 MaxLOD = -1;
	
	// Max LOD that IK is allowed to run.
	// For example if you have MaxLODForIK at 2, it will skip the IK pass on LODs 3 and greater.
	// This only disables IK and does not affect the Root or FK passes.
	// A value of -1 forces the node to execute at all LOD levels. 
	// NOTE: previously named LODThresholdForIK. Saved values are upgraded by a property redirect (see DefaultIKRig.ini).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Performance, meta = (DisplayName = "IK Max LOD"))
	int32 MaxLODForIK = -1;

	// The scalability tier that this node uses is at least this (0 = highest quality, higher = cheaper), so a higher value is a cheaper threshold.
	// The tier normally comes from the a.IKRetarget.ScalabilityTier cvar (typically set per quality level in ini) and is used when the retarget asset's Quality Settings source involves scalability.
	// This threshold is applied on top, so game code can drop individual characters to a cheaper tier (ie characters that are not being viewed) by binding this pin.
	// A value of -1 means no threshold.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Performance, meta = (DisplayName = "Scalability Tier Threshold", PinHiddenByDefault, ClampMin = "-1"))
	int32 ScalabilityTierThreshold = -1;

	// Toggle whether to print warnings about missing or incorrectly configured retarget configurations.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Debug, meta = (NeverAsPin))
	bool bSuppressWarnings = false;

	UPROPERTY()
	bool bUseAttachedParent_DEPRECATED = true;
	
	// FAnimNode_Base interface
	UE_API virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	UE_API virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	UE_API virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	UE_API virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	virtual bool HasPreUpdate() const override { return true; }
	UE_API virtual void PreUpdate(const UAnimInstance* InAnimInstance) override;
	virtual int32 GetLODThreshold() const override { return MaxLOD; }
	// End of FAnimNode_Base interface

	// FAnimNode_CustomProperty interface
	virtual UClass* GetTargetClass() const override {return nullptr;};
	// END FAnimNode_CustomProperty interface

	// access to the runtime processor
	UE_API FIKRetargetProcessor* GetRetargetProcessor();

	// returns true if processor is setup and ready to go, false otherwise
	UE_API bool EnsureProcessorIsInitialized(const USkeletalMeshComponent* TargetMeshComponent);

	// load deprecated properties
	UE_API bool Serialize(FArchive& Ar);
	UE_API void PostSerialize(const FArchive& Ar);

#if WITH_EDITOR
	UE_API double GetAverageExecutionTime() const;
#endif

private:
	
	// the runtime storage for variable values
	UPROPERTY(Transient)
	FInstancedPropertyBag RuntimeVariables;

	// a map of curves bound to property overrides (Name, float)
	// only contains the curves that are present on the anim instance, a missing curve falls back to the override's default value
	UPROPERTY(Transient)
	TMap<FName, float> BoundCurveValues;
	// the names of all curves bound to property overrides, rebuilt when the override version changes
	TArray<FName> BoundCurveNames;
	int32 CachedOverrideVersion = INDEX_NONE;

	// pulls runtime values of variables out of anim instance and stores in RuntimeVariables
	void CopyInputPropertiesToVariables(const UObject* InSourceInstance);

	// fills BoundCurves from the anim instance
	void CopyBoundCurveValues(const UObject* InSourceInstance);
	
	// get a retarget profile that includes settings from the asset, plus any custom profile overrides
	UE_API FRetargetProfile GetMergedRetargetProfile(bool bEnableIK) const;

	// the runtime processor used to run the retarget and generate new poses
	FIKRetargetProcessor Processor;

	// the a.IKRetarget.ScalabilityTier cvar, captured on the game thread in PreUpdate (the cvar is read on the game thread)
	int32 ScalabilityTierFromCVar = INDEX_NONE;

	// cached transforms, copied on the game thread
	TArray<FTransform> PoseToRetargetFromComponentSpace;

	// reusable buffer when retargeting a pose from the anim graph pose pin
	TArray<FTransform> InputLocalTransforms;

	// mapping from required compact bone indices to target mesh bones expected by the retargeter
	TArray< TPair<int32, int32> > CompactToTargetBoneIndexMap;
	
	// the delta time this tick
	float DeltaTime;

	// used to determine when to look for a parent component (prevents constantly searching component hierarchy)
	bool bSearchedForParentComponent = false;

#if WITH_EDITOR
	double AverageExecutionTime;
#endif
};

template<>
struct TStructOpsTypeTraits<FAnimNode_RetargetPoseFromMesh> : public TStructOpsTypeTraitsBase2<FAnimNode_RetargetPoseFromMesh>
{
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
	};
};

#undef UE_API
