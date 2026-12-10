// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "RelativeBodyAnimAttributes.h"
#include "RelativeBodyPhysicsHelpers.h"
#include "RelativeBodyTransform.h"
#include "Retargeter/IKRetargetOps.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Eigen/Dense"

#include "RelativeIKOp.generated.h"

#define UE_API RELATIVEIKOP_API

#define LOCTEXT_NAMESPACE "RelativeIKOp"

struct FIKRigGoal;
struct FKShapeElem;
struct FResolvedBoneChain;
struct FAnimMontageInstance;
struct FIKRetargetRunIKRigOp;
struct FIKRetargetRelativeIKOp;
class UAnimInstance;
class UAnimSequence;
class UPhysicsAsset;
class URelativeBodyBakeAnimNotify;
class URelativePropsBakeAnimNotify;

UENUM(BlueprintType)
enum class EDistanceWeightMode : uint8
{
	// Constant   UMETA(DisplayName = "Constant"),
	Linear     UMETA(DisplayName = "Linear"),
	Quadratic  UMETA(DisplayName = "Quadratic"),
	Cubic      UMETA(DisplayName = "Cubic"),
	Quartic    UMETA(DisplayName = "Quartic"),
	// Quintic    UMETA(DisplayName = "Quintic")
};

// Debug info for individual body pair contributions
struct FDebugRelativeTargetPairSpace
{
	FVector PairRangeStart;
	FVector PairRangeEnd;

	double TargetAlpha;
	FDoubleInterval FeasibleRange;
};

// Debug draw info for goal (with individual pair goal targets)
struct FDebugDrawTargetGoal
{
	FVector Goal;
	TArray<FVector> PairTargets;
};

// Debug draw info for source or target pair
struct FDebugDrawBodyPair
{
	int32 NodeIdxA;
	int32 NodeIdxB;
	
	FVector PosA_A;
	FVector PosB_B;
	
	bool bFullPos;
	FVector PosB_A;
	FVector PosA_B;

	double Weight;
};

// Debug physics body info
struct FDebugDrawBodyInfo
{
	FName BodyName;
	double Scale;
	FTransform BoneTfm;
	FTransform RetargetTfm = FTransform::Identity;
};

struct FDebugBodyTfmInfo
{
	FVector Center;
	FVector TfmX;
	FVector TfmY;
	FVector TfmZ;
};

// Used to hold all debug draw info for convenience
struct FDebugRelativeIKDrawInfo
{
	// Source/target vert pair info
	TArray<FDebugDrawBodyPair> SourcePairVerts;
	TArray<FDebugDrawBodyPair> TargetPairVerts;

	// Body info
	TArray<FDebugDrawBodyInfo> SourceBodyInfo;
	TArray<FDebugDrawBodyInfo> TargetBodyInfo;

	// Body transform vecs
	TArray<FDebugBodyTfmInfo> SourceTfmInfo;
	TArray<FDebugBodyTfmInfo> TargetTfmInfo;

	// Debug info for retarget pairs
	TArray<FDebugRelativeTargetPairSpace> PairRetargetInfo;
	// Final goal points with contributions
	TArray<FDebugDrawTargetGoal> TargetGoals;

	TArray<FName> TargetDomainBones;
};

UENUM(BlueprintType)
enum class EPinBoneScaleMode : uint8
{
	// Copy source scale
	CopySourceScale,
	// Fixed scale factor
	ApplyFixedScale,
};

USTRUCT(BlueprintType)
struct FPinBoneSettings
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pinning", meta=(ReinitializeOnEdit))
	FName SourceBoneName;
	
	// The method used to calculate the translation of the pinned bone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pinning", meta=(ReinitializeOnEdit))
	EPinBoneTranslationMode TranslationMode = EPinBoneTranslationMode::CopyGlobalPosition;
	
	// The method used to calculate the rotation of the pinned bone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pinning", meta=(ReinitializeOnEdit))
	EPinBoneRotationMode RotationMode = EPinBoneRotationMode::CopyGlobalRotation;
	
	// The method used to calculate the scale of the pinned bone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pinning", meta=(ReinitializeOnEdit))
	EPinBoneScaleMode ScaleMode = EPinBoneScaleMode::CopySourceScale;
	
	// Default scale for prop attach bone (fixed mode, also init scale for scale solver)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pinning", meta=(ReinitializeOnEdit, ClampMin = "0.25", ClampMax = "4"))
	double AttachScale = 1.0;

	// TODO: Remove this
	// Prop physics asset (can be set up at runtime)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection", meta=(ReinitializeOnEdit))
	TObjectPtr<UPhysicsAsset> PropPhysicsAsset;
};

struct FRelativeIKFrameBoneConstraint
{
	// NOTE: For general planar constraint types (would have to make fully-coupled matrix)
	double Weight;
	double FeasibilityWeight;
	FVector WeightVec;
	FVector Radial;
	FVector Offset;
	bool bAmplifyCloseWeight;
	double SourceDist;
};

// Temporary structure for using old-notify data to create/update
struct FRelativeIKCacheNotifyData
{
	// TODO: write remaining linkup functions here (from anim preupdate/smoothing)
	void AnimGraphPreUpdate(USkeletalMeshComponent& SourceMeshComponent, USkeletalMeshComponent& TargetMeshComponent);
	
	void UpdateAnimPlayhead(float FrameTime);
	void UpdateAnimSeqData(UAnimSequence* Sequence);
	void PreUpdateMontagePlayhead();
	void SetupRelativeIKNotifyInfoMontage();
	void UpdateRelativeIKNotifyInfoAnimSeq(UAnimInstance* SourceAnimInstance);
	
	void ResetCacheNotifyInfo();
	void UpdateCacheNotifyInfo(URelativeBodyBakeAnimNotify* NotifyInfo);
	void UpdateCachePropNotifyInfo(URelativePropsBakeAnimNotify* NotifyInfo);
	
	void SampleCompSpacePose(TArray<FTransform>& OutPose, const FBoneContainer& BoneContainer, const FReferenceSkeleton& RefSkel, double Time);
	void ComputePairBoneSpeeds(TArray<double>& OutFrameSpeeds, float Time, float SampleRate, int32 NumSamples, const TArray<FName>& PairBones);
	TConstArrayView<FVector3f> ApplyTemporalSmoothing(float Time, float SampleRate, int32 SmoothRadius, int32 NumSamples, int32 NumBodies, const TArray<FVector3f>& PairLocalVerts, const TArray<double>& PairBoneSpeeds);
	
	// For runtime smoothing
	TArray<FVector3f> SmoothedPoints;
	
	// Cached montage instance/segment info for early-out matching in preupdate
	const FAnimMontageInstance* MontageInstance;
	float SegmentStartTime;
	float SegmentEndTime;
	
	// Temporarily compute UID from Sequence FName (WIP)
	uint32 CachedUID = 0;
	
	// Cache notify-related data for faster weighted goal computations
	TObjectPtr<const UAnimSequence> CacheSourceAnimSequence;
	TObjectPtr<const URelativeBodyBakeAnimNotify> CachedNotifyInfo;
	TObjectPtr<const URelativePropsBakeAnimNotify> CachedPropNotifyInfo;
	
	float AnimSeqPlayHead;
	float MeshSampleRate;
	float PropSampleRate;
};

// Simple overlay class for copy-on-write of Pose TArray<FTransform>
class FPoseOverlay
{
public:
	FPoseOverlay() : Pose(nullptr) {};
	
	void Reset(const TArray<FTransform>& InPose)
	{
		Pose = &InPose;
		PoseUpdate.Reset();
	}
	
	const FTransform& operator[](int32 Index) const
		{
			const FTransform* Tfm = PoseUpdate.Find(Index);
			if (!Tfm)
			{
				return (*Pose)[Index];
			}
			return *Tfm;
		};
	
	// Return the (writeable) overlay transform for the given bone index
	FTransform& OverlayTransform(int32 Index)
	{
		FTransform* Tfm = PoseUpdate.Find(Index);
		if (!Tfm)
		{
			Tfm = &PoseUpdate.Add(Index, (*Pose)[Index]);
		}
		return *Tfm;
	}
	
	const TArray<FTransform>& GetBasePose() const
	{
		return *Pose;
	}
	
	bool IsValidIndex(int32 Index) const
	{
		return Pose->IsValidIndex(Index);
	}
	
private:
	
	const TArray<FTransform>* Pose;
	// TODO: Profile to check if hash map or linear TArray options are better
	TSortedMap<int32, FTransform> PoseUpdate;
};


// Container for relative ik target pointers and graph effect indices
// NOTE: This is heavily coupled to the graph structure of relik bake data
struct FRelativeIKTargetContainer
{
	// TODO: Probably replace this with something else later
	enum ETargetType
	{
		IKGoal,
		PinBone,
		Pelvis,
	};
	
	struct FTargetApplyInfo
	{
		FIKRigGoal* IKGoal = nullptr;
	};
	
	// Clear all container data (reset per-frame)
	void Reset(int32 NumNodes);

	// Number of targets in container
	int32 NumTargets() const {return Targets.Num();};

	// Add target by node index, requires add in monotonic order of nodes (sorted)
	void AddTarget(int32 NodeIdx, FName BoneName, FIKRigGoal* IKGoalIndex);
	// Add effect edge-node index for target
	void AddTargetEffectEdgeNode(int32 TargetIdx, int32 EdgeNodeIdx);

	// Find target index from node idx
	int32 FindTargetIndex(int32 NodeIdx) const;
	// Find target w/ specified bone
	int32 FindTargetByBone(FName BoneName) const;
	// Get NodeIdx from target idx
	int32 GetNodeIndex(int32 TargetIdx) const;
	// Target effect indices
	TArrayView<const int32> GetEffectIndices(int32 TargetIdx) const;


	// Target types (potentially replace with virt ptrs)
	TArray<FTargetApplyInfo> Targets;
	// Node index for each target (added sorted, see FIKRetargetRelativeIKOp::SetupTargetContainer)
	TArray<int32> TargetNodeIndices;
	// Node bone name for each target
	TArray<FName> TargetNodeBones;
	// TODO: Potentially use sparse index for keeping accessors close together (profile to check if build-time costs more than access)
	// Effect indices for all targets
	TArray<TArray<int32>> TargetEdgeNodeEffectIndices;
};

struct FRelativeIKNodeRuntimeData
{
	int32 SourceSkelIndex = INDEX_NONE;
	int32 TargetSkelIndex = INDEX_NONE;
	FTransform TargetOffsetTfm = FTransform::Identity;
	FQuat TargetDeltaRot = FQuat::Identity;
	int32 ChainStartBoneIndex = INDEX_NONE;
	double ChainLength = 0.0;
	double FixedAttachScale = 1.0;
};

// Holds per-node (primarily target) data we plan to keep around between frames
struct FRelativeIKNodeDeltaData
{
	// TODO: Should we use target vs source loc?
	FVector PrevSourceLocation = FVector::ZeroVector;
	double PrevAttachScale = 1.0;
	FVector PrevPropDeltaPos = FVector::ZeroVector;
};

struct FRelativeIKPinBoneData
{
	EPinBoneTranslationMode TranslationMode;
	EPinBoneRotationMode RotationMode;
	EPinBoneScaleMode ScaleMode;

	// TODO: Do we still need bone?
	FName TargetBone;
		
	int32 SourceBoneIndex;
	int32 TargetBoneIndex;
	
	double AttachScale;
	FTransform SourceTargetOffsetTfm;
	FTransform SourceLocalRefTfm;
	FTransform TargetLocalRefTfm;
	FQuat RefRotDelta;
	
	// TODO: Ideally remove this and have data baked in if necessary
	TObjectPtr<UPhysicsAsset> PropPhysicsAsset;
};

struct FRelativeIKSolveResult
{
	FVector PositionDelta = FVector::ZeroVector;
	FVector BlendWeight = FVector::ZeroVector;
	double ScaleDelta = 0.0;
};


USTRUCT(BlueprintType, meta = (DisplayName = "Relative IK Settings"))
struct FIKRetargetRelativeIKOpSettings : public FIKRetargetOpSettingsBase
{
	GENERATED_BODY()

	UE_API virtual const UClass* GetControllerType() const override;

	UE_API virtual void CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom) override;

	// Target mesh physics asset for retargeting relative body pair vertices
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics", meta=(ReinitializeOnEdit))
	TObjectPtr<UPhysicsAsset> TargetPhysicsAssetOverride;

	// Physics body source -> target name mapping 
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Source Target Mapping", meta=(ReinitializeOnEdit))
	TMap<FName,FName> BodyMapping;

	// Maximum distance for which prop-floor info is baked
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters", meta=(ClampMin = "0.1"))
	double FloorThreshold = 50.0;
	
	// Maximum distance for which prop-floor info is baked
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters", meta=(ClampMin = "0.0"))
    double FloorConstraintScalar = 10.00;
	
	// List of bones to pin. Should include all attach bones that may be affected by relative ik bake data 
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Settings", meta=(ReinitializeOnEdit))
	TArray<FPinBoneSettings> PinPropBones;
	
	// Maximum distance for which body pair info is baked
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters", meta=(ClampMin = "0.1"))
	double DistanceThreshold = 70.00;

	// DistHalfPointLambda*DistanceThreshold is the place where distance weight value be 0.5
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters", meta=(ClampMin = "0.01", ClampMax = "0.99"))
	double DistHalfPointLambda = 0.15;

	// DistHalfPointLambda*DistanceThreshold is the place where distance weight value be 0.5
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters")
	EDistanceWeightMode DistanceWeightMode = EDistanceWeightMode::Quadratic;

	// Bias feasibility distance weighting relative to distance threshold (+ increase target feasibility/- reduced target feasibility)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters")
	double FeasibilityLengthBias = 0.0;

	// IK Goal normalization (internally multiplied by total of contribution weights)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters", meta=(ClampMin = "0", ClampMax = "1"))
	double ContributionSumWeight = 1.0;

	// Frames of temporal smoothing of body pair verts (0 is no smoothing)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters", meta=(ClampMin = "0", ClampMax = "60"))
	int32 TemporalSmoothingRadius = 5;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters")
	bool AdaptiveTemporalSmoothing = false;

	// Ignore source scaling when computing relative distance relationships
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Parameters")
	bool bIgnoreSourceScale = true;

	// Alpha from contact-body to secondary body representation in contribution pairs
	UPROPERTY(BlueprintReadWrite, Category = "Parameters")
	double RetargetContactAlpha = 0.5;

	// Alpha between primary and secondary pair distance relationship
	UPROPERTY(BlueprintReadWrite, Category = "Parameters")
	double RetargetSpringAlpha = 0.5;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Importance Weight")
	bool bApplyImportanceWeighting = true;
	
	// TODO: Maybe use IKGoal bones (or detail customization to set automatically)
	// Amplify solve weight when "important bones" are close to props
	// UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Importance Weight")
	// TArray<FName> ImportantBones;
	
	// Start amplifying weight at this distance (close-ish to prop)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Importance Weight", meta=(ClampMin = "1.0"))
	double AmplifyCloseThreshold = 5.0;

	// Max weight increase cap distance (very close to prop)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Importance Weight", meta=(ClampMin = "0.1"))
	double AmplifyCloseDistance = 3.0;

	// Bias feasibility distance weighting relative to distance threshold (+ increase target feasibility/- reduced target feasibility)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Importance Weight", meta=(ClampMin = "1.0", ClampMax = "20.0"))
	double AmplifyScale = 6.0;

	// Draw source and target body pair relationships for current animation
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bDebugDrawBodyPairs = false;

	// Draw full retarget space (quad) pair relationships
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta=(NotOverrideable))
	TArray<FName> DebugFullRetargetPairBones;

	// Draw each pair's goal contribution (white) and show weighted final goal location (yellow)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bDebugDrawGoalContributions = false;

	// Draw retarget pair-line for each pair contribution 
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bDebugDrawRetargetVertAverages = false;

	// Display source and target physics bodies for baked data
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bDebugDrawPhysicsBodies = false;

	// Show body-local transform setup (like baked verts)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bDebugDrawBodyTransforms = false;

	// Run op and display debug info but DON'T update IK Goals
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bDryRun = false;
	
	// Regularization additive constant for stabilizing multibone solve, the higher the body bones will stay at original position
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Solver", meta=(ClampMin = "0.000001"))
	double MultiBoneRegularization = 0.001;
	
	// Regularization additive constant for stabilizing prop bone position, the higher the prop bones will stay at original position
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Solver", meta=(ClampMin = "0.000001"))
	double PropBoneRegularization = 0.001;

	// Add Props damping as a parameter for optimization
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Damping",  meta=(ReinitializeOnEdit))
	bool bSolveWithPropDamping = false;
	
	// Props Damping change ratio which allow to change per frame
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Damping", meta=(ClampMin = "0.0001", ClampMax = "10"))
	double PropDampingLearningRate = 0.1;
	
	// Props damping change range is [+-]PropDampingRange*(1+PropVelocity)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Damping", meta=(ClampMin = "0", ClampMax = "10"))
	double PropDampingRange = 0.25;
		
	// Add Props scale as a parameter for optimization
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Scaling")
	bool bSolveWithPropScale = false;
	
	// Props scalar change ratio which allow to change per frame
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Scaling", meta=(ClampMin = "0.0001", ClampMax = "10"))
	double PropScalarLearningRate = 0.001;
	
	// Test Parameter for prop scalar range allow to change, it will clamp prop scalar between [PinPropBone.Propscalar-PropScalarRange, PinPropBone.Propscalar+PropScalarRange]
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Scaling", meta=(ClampMin = "0", ClampMax = "10"))
	double PropScalarRange = 0.25;
	
	// Regularization additive constant for stabilizing prop bone scalar, the higher the prop bones will stay at original Propscalar set in PinPropBone Settings 
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prop Scaling", meta=(ClampMin = "0.001"))
	double PropScalarDamping = 500;

	// Enable Collison push out for Ikgoals and Props
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection")
	bool bEnableIntersectPushOut = true;
	
	// FIXME: I don't think we need reinit for this one
	// Target mesh physics asset for Intersect push out
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection", meta=(ReinitializeOnEdit))
	TObjectPtr<UPhysicsAsset> IntersectPhysicsAssetOverride;

	// TODO: Move to average delta-dir approach?
	// Iteration count for the intersect push-out loop
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection", meta=(ClampMin = "0", ClampMax = "10"))
	int32 IntersectPushOutIter = 1;
	
	// Max distance to glue bodies (very close to a body)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection", meta=(ClampMin = "0.01"))
	double GlueThreshold = 5;
	
	// Max distance to glue bodies (very close to a body)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection", meta=(ClampMin = "0.01"))
	double IntersectOffsetScale = 1;
	
	// Bone names with attached physics bodies to do trivial intersection against
	// **NOTE: Only Sphere, Capsule and Box bodies currently supported**
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection", meta=(NotOverrideable))
	TArray<FName> IntersectBodies;

	// Apply prop pin post-solve
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test Features")
	bool bApplyPostSolvePinning = true;
	
	// Blend from relative ik pin bone to source location
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test Features", meta=(ClampMin = "0", ClampMax = "1"))
	double BlendPinsToSource = 0.0;
};

USTRUCT(BlueprintType, meta = (DisplayName = "Relative IK Goals"))
struct FIKRetargetRelativeIKOp : public FIKRetargetOpBase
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

	UE_API virtual void RunAfterParent(FIKRetargetProcessor& InProcessor,
		const double InDeltaTime,
		const TArray<FTransform>& InSourceGlobalPose,
		TArray<FTransform>& OutTargetGlobalPose) override;

	UE_API virtual void AnimGraphPreUpdateMainThread(USkeletalMeshComponent& SourceMeshComponent, USkeletalMeshComponent& TargetMeshComponent) override;

	UE_API virtual void OnAddedToStack(const UIKRetargeter* InRetargetAsset, const FIKRetargetOpBase* InParentOp) override;

	UE_API virtual FIKRetargetOpSettingsBase* GetSettings() override;
	
	UE_API virtual const UScriptStruct* GetSettingsType() const override;
	
	UE_API virtual const UScriptStruct* GetType() const override;
	
	UE_API virtual const UScriptStruct* GetParentOpType() const override;

	UE_API virtual void OnParentReinitPropertyEdited(const FIKRetargetOpBase& InParentOp, const FPropertyChangedEvent* InPropertyChangedEvent) override;

	UPROPERTY()
	FIKRetargetRelativeIKOpSettings Settings;

private:
	void InitializeBoneChainInfo(const FIKRetargetProcessor& InProcessor, const FIKRetargetRunIKRigOp* ParentRigOp);
	void InitializeSkelInfo(const FRetargetSkeleton& InSourceSkeleton, const FTargetSkeleton& InTargetSkeleton);
	
	// Initialize static data required for bone-pinning per-frame, called from Initialize()
	void InitializePinData(const FIKRetargetProcessor& Processor);
	
	// Setup pin bone transforms for pins that are relative ik targets
	void PreupdateTargetPins(
		const FIKRetargetProcessor& Processor,
		const TArray<FTransform>& InSourceGlobalPose,
		FPoseOverlay& OutPoseOverlay);
	
	// Setup target pins (IK goals) to blended location from input data
	void PreupdateTargetOverlayTransforms(FPoseOverlay& OutPoseOverlay);
	
	// Compute Transform for pinned bone from settings and source transform
	FTransform ComputePinBoneTransform(
		const FRelativeIKPinBoneData& PinData,
		const FIKRetargetProcessor& Processor,
		const TArray<FTransform>& InSourceGlobalPose,
		const TArray<FTransform>& OutTargetGlobalPose);
	
	// Get parent transform for bone index
	static const FTransform& GetParentTransform(const FRetargetSkeleton& Skeleton, const int32 BoneIndex, const TArray<FTransform>& InPose);
	
	// Setup runtime data for relik pairs
	void SetupNodeRuntimeData(FIKRetargetProcessor& Processor, const TArray<FTransform>& SourcePose, const FPoseOverlay& PoseOverlay);
	// Setup relik target data
	void SetupRelativeIKTargets(FIKRetargetProcessor& Processor);
	// Possibly reset node delta data
	void SetupNodeDeltaData(const TArray<FTransform>& SourcePose);
	// Update chain info for nodes that can be targets
	void UpdateNodeChainInfo(const FPoseOverlay& TargetPose, int32 NodeIdx, FName TargetBoneName);
	
	// Compute Frame constraints from pair info and current skeleton pose
	void ComputeFramePairConstraints(
		double SourceScale,
		const TArray<FTransform>& SourcePose,
		const FPoseOverlay& PoseOverlay,
		FDebugRelativeIKDrawInfo& DebugInfo);
	
	// Increase target-target weight on bones that are very close together
	void AmplifyImportanceWeights();
	
	// Solve coupled weight matrix (possibly with attach scaling)
	void SolveCoupledPairConstraints(TArray<FRelativeIKSolveResult>& SolveDeltas, const TArray<FVector>& InVelocity, const double DeltaTime);
	
	// Build the block-diagonal (uncoupled dim blocks)
	void BuildBlockDiagonalDeltas(Eigen::MatrixXd& Weights, Eigen::MatrixXd& Offsets, const TArray<int32>& ScaleTargets);
	
	// Build scale-rows (fully coupled)
	void BuildCoupledScaling(Eigen::MatrixXd& Weights, Eigen::MatrixXd& Offsets, const TArray<int32>& ScaleTargets);
	
	void ApplyDeltas(FPoseOverlay& OutPoseOverlay, const TArray<FRelativeIKSolveResult>& SolveDeltas);
	
	// Apply single/multibody pushout (pose overlay in/out)
	void IntersectPushOut(FPoseOverlay& OutPoseOverlay, FIKRetargetProcessor& Processor, FDebugRelativeIKDrawInfo& DebugInfo);

	// Update IK goal targets from pose overlay
	void UpdateIKGoalTargets(TArray<FIKRigGoal>& OutIKGoals, const FPoseOverlay& PoseOverlay);

	FName ApplyBodyMap(FName BodyName) const;

	// TODO: Temporary notify/cache handling setup
	void ResetCacheNotifyData();
	void LoadAttribsFromNotifyData();

	// Source/target body-transform builders. Source path delegates to UE::RelativeBody;
	// target path composes with NodeRuntimeData[NodeIdx].TargetDeltaRot (retarget-specific).
	void ComputeSourceBodyTransform(FRelativeBodyTransform& OutTransform, int32 NodeIdx, const FTransform& GlobalTfm, double SourceScale) const;
	void ComputeTargetBodyTransform(FRelativeBodyTransform& OutTransform, int32 NodeIdx, const FTransform& GlobalTfm) const;


	void ComputeNodeFeasibilityRange(FDoubleInterval& OutFeasibleRange, const FPoseOverlay& OutPoseOverlay, int32 NodeIdx, const FVector& TargetOffsetVec);

	FVector GoalLocBlendCompSpace(const FIKRigGoal* Goal, const FTransform& BoneTfm) const;

	static bool CalcLineSphereIntersect(FDoubleInterval& OutRange, const FVector& Center, double Radius, const FVector& StartPoint, const FVector& EndPoint);

	// Physics body / shape query helpers live in UE::RelativeBody — see RelativeBodyPhysicsHelpers.h.

	static double GetDistanceWeight(EDistanceWeightMode DistanceWeightMode, double Distance, double DistThreshold, double DistHalfPointLambda = 0.5);

#if WITH_EDITOR
public:
	UE_API virtual void DebugDraw(
		FPrimitiveDrawInterface* InPDI,
		const FTransform& InSourceTransform,
		const FTransform& InComponentTransform,
		const double InComponentScale,
		const FIKRetargetDebugDrawState& InEditorState) const override;

	virtual bool HasDebugDrawing() override { return true; };
	
	UE_API virtual void UpdateFromAnimSequence(UAnimSequence* Sequence, float FrameTime) override;

private:
	void DebugDrawBodyPairs(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugDrawBodyPair>& BodyPairs, bool bTargetPoseOverride=false) const;
	void DebugDrawGoalContributions(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugDrawTargetGoal>& GoalInfoLis) const;
	void DebugDrawPairVertRetarget(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugRelativeTargetPairSpace>& RetargetPairList) const;
	void DebugDrawBodies(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, UPhysicsAsset* PhysAsset, const TArray<FDebugDrawBodyInfo>& PhysBodies, bool TargetPAForSource) const;
	void DebugDrawPhysBody(FPrimitiveDrawInterface* InPDI, const FTransform& ParentTransform, double Scale, const FKShapeElem* ShapeElem, const FLinearColor& Color) const;
	void DebugDrawBodyCoords(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugBodyTfmInfo>& BodyTfms) const;

	void UpdateDebugInfo(double SourceScale, const FIKRetargetProcessor& Processor, const TArray<FTransform>& SourcePose, const FPoseOverlay& OutPoseOverlay, const FDebugRelativeIKDrawInfo& LocalDebugInfo);
	void ResetDebugInfo();

	// Collection of all debug structures
	FDebugRelativeIKDrawInfo DebugDrawInfo;
	
	static UE_API FCriticalSection DebugDataMutex;
#endif
private:
	
	// TObjectPtr<const UPhysicsAsset> SourcePhysicsAsset;
	TObjectPtr<const UPhysicsAsset> TargetPhysicsAsset;
	
	TObjectPtr<const UIKRigDefinition> TargetIKRig;

	// TODO: Get rid of all or nearly all cache vars (compute per-frame)
	// Init pose reference so we can get bone delta rotations
	const FResolvedRetargetPose* SourceInitPose = nullptr;
	const FResolvedRetargetPose* TargetInitPose = nullptr;
	TMap<FName, const FResolvedBoneChain*> CacheBoneChains;
	
	// Static pin bone data (contains data from initialize for applying pin modes)
	TArray<FRelativeIKPinBoneData> PinBoneData;
	
	// Baked anim attribute graph/frame data
	FRelativeIKGraphInfo AttributeGraphData;
	FRelativeIKFrameData AttributeFrameData;
	
	// Copy-on-Write target data
	FPoseOverlay TargetPoseOverlay;
	
	// Global (i.e. "Floor" node index, past end of skeletons but positive)
	int32 GlobalIndicatorIndex = INDEX_NONE;

	// UID for tracking if anim graph attribs are reset
	uint32 GraphUID = 0;
	// Per-frame Target (ik goal/pin bone) data
	FRelativeIKTargetContainer RelativeIKTargetContainer;
	// Multi-frame (delta) target data
	TArray<FRelativeIKNodeDeltaData> NodeDeltaData;
	// Per-frame graph node data (computed at top of ::Run)
	TArray<FRelativeIKNodeRuntimeData> NodeRuntimeData;
	// Per-frame bone constraints
	TArray<FRelativeIKFrameBoneConstraint> FrameBoneConstraints;
	
	// TEMP: Old cache data structure for computing new frame data
	FRelativeIKCacheNotifyData CacheNotifyData;
	
	
	// Prop Damping usage
	bool bPropDampingInitialized=false;
};

/* The blueprint/python API for editing a Relative IK Op */
UCLASS(MinimalAPI, BlueprintType)
class UIKRetargetRelativeIKController : public UIKRetargetOpControllerBase
{
	GENERATED_BODY()
	
public:

	/* Get the current op settings as a struct.
	 * @return FIKRetargetRelativeIKOpSettings struct with the current settings used by the op. */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API FIKRetargetRelativeIKOpSettings GetSettings();

	/* Set the solver settings. Input is a custom struct type for this solver.
	 * @param InSettings a FIKRetargetRelativeIKOpSettings struct containing all the settings to apply to this op */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API void SetSettings(FIKRetargetRelativeIKOpSettings InSettings);
};

#undef LOCTEXT_NAMESPACE

#undef UE_API
