// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StructUtils/PropertyBag.h"
#include "UAF/AnimOps/UAFRetargetMethodDesc.h"
#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"

#include "UAFIKRigRetargetAnimOp.generated.h"

#define UE_API IKRIGUAF_API

class UIKRetargeter;
class USkeleton;
class USkeletalMesh;
struct FReferenceSkeleton;

namespace UE::UAF
{
	class FUAFAnimGraphUpdateContext;

	/**
	 * FUAFIKRigRetargetAnimOp
	 *
	 * IK rig retargets a pose value bundle using FIKRetargetProcessor. The processor works on
	 * full-skeleton component-space poses, so the op scatters bundle bones into a full source pose
	 * and gathers the result back into the target named set, joined by name through FJoinCache.
	 *
	 * Source topology comes from the source mesh via the owning node's refreshed LODPose ref
	 * pose, the target from the evaluation context. When the input already uses the target named
	 * set in local space, bones are overwritten in place (CoW when shared) and curves, attributes
	 * and unjoined bones pass through untouched. A foreign named set goes through a fresh bundle
	 * in the target set instead, keeping input values by name.
	 */
	USTRUCT()
	struct FUAFIKRigRetargetAnimOp : public FUAFRetargetAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFIKRigRetargetAnimOp)

		UE_API FUAFIKRigRetargetAnimOp();
		UE_API explicit FUAFIKRigRetargetAnimOp(UIKRetargeter* InRetargeter);

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

	private:
		// Name joins between the bundle sets and the two reference skeletons, rebuilt when the
		// pairing changes. Entries are ref-skeleton bone indices, INDEX_NONE when unjoined.
		struct FJoinCache
		{
			TArray<int32> SourceSetToBone;
			TArray<int32> TargetSetToBone;
			TArray<int32> TargetSetParentToBone; // INDEX_NONE = no set parent. Only read for joined bones. Bones whose set parent is missing from the target skeleton are skipped.

			TWeakObjectPtr<const USkeletalMesh> SourceMesh;
			TWeakObjectPtr<const USkeletalMesh> TargetMesh;
			// Named sets are schema-owned and never null, pointer identity is the comparison
			const FNamedSetSchema* SourceNamedSet = nullptr;
			const FNamedSetSchema* TargetNamedSet = nullptr;

			// Set when the last build for the stamped pairing failed, so an unusable pairing is not
			// rebuilt every frame
			bool bBuildFailed = false;

			[[nodiscard]] bool IsBuiltFor(const USkeletalMesh* InSourceMesh, const USkeletalMesh* InTargetMesh,
				const FNamedSetSchema& InSourceNamedSet, const FNamedSetSchema& InTargetNamedSet) const
			{
				// Callers guarantee non-null meshes, so a stale weak pointer resolves to null and never matches
				return SourceMesh.Get() == InSourceMesh && TargetMesh.Get() == InTargetMesh
					&& SourceNamedSet == &InSourceNamedSet && TargetNamedSet == &InTargetNamedSet;
			}
		};

		bool RefreshJoinCache(const USkeletalMesh* InSourceMesh, const FReferenceSkeleton& InSourceRefSkeleton,
			const USkeletalMesh* InTargetMesh, const FNamedSetSchema& InSourceNamedSet,
			const FNamedSetSchema& InTargetNamedSet);
		void GatherSourcePose(const FReferenceSkeleton& InSourceRefSkeleton, const FPoseValueBundle& InInputPose);
		void WriteRetargetedPose(const TArray<FTransform>& InTargetGlobalPose, FPoseValueBundle& OutPose) const;

		TStrongObjectPtr<UIKRetargeter> Retargeter;

		FIKRetargetProcessor Processor;
		FRetargetProfile Profile;
		FJoinCache JoinCache;

		// Pairing that failed processor initialization, retried only when it changes. Prevents
		// a broken setup from paying for a full init and a warning burst every frame.
		TWeakObjectPtr<const USkeletalMesh> FailedInitSourceMesh;
		TWeakObjectPtr<const USkeletalMesh> FailedInitTargetMesh;
		TWeakObjectPtr<const UIKRetargeter> FailedInitRetargeter;
		int32 FailedInitRetargeterVersion = INDEX_NONE;

		// Full source skeleton poses. SourceLocalPose is refilled from bind pose every evaluation
		// so bones outside the current bundle read as bind pose.
		TArray<FTransform> SourceLocalPose;
		TArray<FTransform> SourceGlobalPose;

		// Curve values handed to the processor each evaluation (override-bound curves)
		TMap<FName, float> InputCurveValues;

		// Variable values in the retargeter asset's bag layout, seeded by InitRuntimeVariables and
		// refreshed during update before evaluation.
		FInstancedPropertyBag RuntimeVariables;

		friend struct FUAFIKRigRetargetMethodDesc;
	};

	/**
	 * FUAFIKRigRetargetMethodDesc
	 *
	 * Retargets a pose using an IK Retargeter asset.
	 *
	 * TODO: RunRetargeter returns bones only, so IKRig curve-remap settings are not applied;
	 * curves are copied through by name instead.
	 * TODO: The value evaluator exposes no delta time, so temporal ops (speed planting, filtered
	 * constraints) currently receive zero. Stateless ops are unaffected.
	 */
	USTRUCT(DisplayName = "IK Rig Retarget")
	struct FUAFIKRigRetargetMethodDesc : public FUAFRetargetMethodDesc
	{
		GENERATED_BODY()

		// The IK Retargeter asset to retarget with.

		UPROPERTY(EditAnywhere, Category = Retarget)
		FBindableObject IKRetargeter;

		// One bindable property per variable in the retargeter asset. Values can be edited
		// directly or bound to graph variables.
		UPROPERTY(EditAnywhere, Category = Retarget, meta = (FixedLayout))
		FInstancedPropertyBag VariableBindings;

		UE_API FUAFIKRigRetargetMethodDesc();

		// FUAFRetargetMethodDesc impl
		UE_API virtual TUniquePtr<FUAFRetargetAnimOp> CreateOp() const override;
		UE_API virtual void EvaluateVariableBindings(const FUAFAnimGraphUpdateContext& InContext, FUAFAnimOp* InOp) const override;

#if WITH_EDITORONLY_DATA
		// Rebuilds VariableBindings from the assigned retargeter's variables, preserving existing
		// bindings and edited values for variables that still exist
		UE_API void RefreshVariableBindings();

		// StructOps API
		void PostSerialize(const FArchive& Ar);
		bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);
#endif

	private:
		// Initializes runtime variable bag from its retargeter and bakes the node's
		// edited constants over the asset values. Runs at op creation and again whenever a
		// bound retargeter swaps the asset.
		void InitRuntimeVariables(FUAFIKRigRetargetAnimOp& InOp) const;
	};
}

#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<UE::UAF::FUAFIKRigRetargetMethodDesc> : TStructOpsTypeTraitsBase2<UE::UAF::FUAFIKRigRetargetMethodDesc>
{
	enum
	{
		WithPostSerialize = true,
		WithImportTextItem = true,
	};
};
#endif

#undef UE_API
