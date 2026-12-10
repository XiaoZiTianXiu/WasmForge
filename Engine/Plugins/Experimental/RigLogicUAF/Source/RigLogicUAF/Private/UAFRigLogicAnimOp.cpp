// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFRigLogicAnimOp.h"

#include "RigLogicInstanceDataPool.h"
#include "RigLogicUAF.h"

#include "DNAIndexMapping.h"
#include "RigLogic.h"
#include "RigInstance.h"
#include "SharedRigRuntimeContext.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"

#include <tdm/TDM.h>

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFRigLogicAnimOp)

namespace UE::UAF
{
	using FCachedIndexedCurve = TBaseBlendedCurve<FDefaultAllocator, UE::Anim::FCurveElementIndexed>;

	/**
	 * Unifies access to a pose's float curves across the two storage layouts, which can coexist:
	 *   - Bound:   Curves backed by Curve Metadata live in a typed set addressed by a pre-cached FAttributeSetIndex (O(1)).
	 *   - Unbound: Curves without metadata live in a name-keyed map looked up by FName (O(log N).
	 * Each curve is routed individually: A valid bound index reads/writes the bound set, otherwise the
	 * unbound map (by name). The unbound map is resolved read-only on construction and is created lazily
	 * on the first write of a curve that has no bound slot, so reads never mutate the pose.
	 */
	struct FFloatCurveAccessor
	{
		FPoseValueBundle* Pose = nullptr;
		TBoundValueMap<FFloatAnimationAttribute>* Bound = nullptr;
		TUnboundValueMap<FFloatAnimationAttribute>* Unbound = nullptr;

		/**
		 * Build an accessor over a pose. Resolves the bound typed set and any existing unbound map.
		 * Does not create the unbound map, that happens lazily in Set, so constructing/reading never mutates the pose.
		 */
		[[nodiscard]] static FFloatCurveAccessor For(FPoseValueBundle& InPose)
		{
			FFloatCurveAccessor Accessor;
			Accessor.Pose = &InPose;
			Accessor.Bound = InPose.FindFloatCurves();
			Accessor.Unbound = InPose.GetUnboundValueMaps().Find<FFloatAnimationAttribute>();
			return Accessor;
		}

		[[nodiscard]] bool IsValid() const { return Pose != nullptr; }

		/** Reads a curve value. A valid bound index reads the bound set, otherwise the unbound map by name.
		 *  Returns false if the curve is in neither. */
		[[nodiscard]] bool TryGet(FName Name, FAttributeSetIndex BoundIndex, float& OutValue) const
		{
			if (Bound && BoundIndex.IsValid())
			{
				OutValue = Bound->GetValue(BoundIndex).Value;
				return true;
			}
			if (Unbound)
			{
				if (const FFloatAnimationAttribute* Attr = Unbound->Find(Name))
				{
					OutValue = Attr->Value;
					return true;
				}
			}
			return false;
		}

		/** Writes a curve value. A valid bound index writes the bound set, otherwise the unbound
		 *  map by name, creating the unbound map on the pose on first use. */
		void Set(FName Name, FAttributeSetIndex BoundIndex, float Value)
		{
			if (Bound && BoundIndex.IsValid())
			{
				Bound->SetValue(BoundIndex, FFloatAnimationAttribute{ Value });
				return;
			}
			if (!Unbound && Pose)
			{
				Unbound = Pose->GetUnboundValueMaps().FindOrAdd<FFloatAnimationAttribute>();
			}
			if (Unbound)
			{
				if (FFloatAnimationAttribute* Existing = Unbound->Find(Name))
				{
					Existing->Value = Value;
				}
				else
				{
					Unbound->Add(Name, FFloatAnimationAttribute{Value});
				}
			}
		}
	};

		
	// ---------------------------------------------------------------------------
	// Helper functions for the RigLogic evaluation steps.
	// ---------------------------------------------------------------------------

	/** Compute the delta rotation between the neutral pose and the current bone rotation for a driver joint. */
	static FORCEINLINE tdm::fquat ComputeDriverJointDelta(
		const TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms,
		const FDriverJointMapping& Mapping,
		const float* NeutralJointValues,
		uint16 AttrCountPerJoint)
	{
		const FQuat Rotation = BoneTransforms.GetValue(FAttributeSetIndex(Mapping.BoneIndex)).Value.GetRotation();
		const int32 AttrIndex = Mapping.DNAJointIndex * AttrCountPerJoint;

		const tdm::fquat NeutralRotation{
			NeutralJointValues[AttrIndex + 3], NeutralJointValues[AttrIndex + 4],
			NeutralJointValues[AttrIndex + 5], NeutralJointValues[AttrIndex + 6] };
		const tdm::fquat AbsPoseRotation{
			static_cast<float>(Rotation.X), static_cast<float>(Rotation.Y),
			static_cast<float>(Rotation.Z), static_cast<float>(Rotation.W) };
		return tdm::inverse(NeutralRotation) * AbsPoseRotation;
	}

	static void RunUpdateControlCurves(
		FRigInstance* InRigInstance,
		const FFloatCurveAccessor& FloatCurves,
		const FCachedIndexedCurve& ControlAttributeCurves,
		const FCachedCurveIndexMap& ControlCurveIndexMap,
		const FCachedIndexedCurve& MLMaskCurves,
		const FCachedCurveIndexMap& MLMaskCurveIndexMap,
		const TArrayView<const float> NeutralJointValues,
		const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms,
		const TArray<FDriverJointMapping>& SparseDriverMappings,
		const TArray<FDriverJointMapping>& DenseDriverMappings)
	{
		constexpr uint16 ATTR_COUNT_PER_JOINT = FUAFRigLogicAnimOp::ATTR_COUNT_PER_JOINT;

		TArrayView<float> RawControlBuffer = InRigInstance->GetRawControlValues();

		// Feed facial expression control curves.
		int32 CurveIdx = 0;
		ControlAttributeCurves.ForEachElement([&](const UE::Anim::FCurveElementIndexed& ControlCurve)
		{
			float Value;
			if (ControlCurve.Index != INDEX_NONE && FloatCurves.TryGet(ControlCurve.Name, ControlCurveIndexMap[CurveIdx], Value))
			{
				RawControlBuffer[ControlCurve.Index] = Value;
			}
			CurveIdx++;
		});

		// Sparse driver joints are not guaranteed to supply all quaternion attributes.
		for (const FDriverJointMapping& Mapping : SparseDriverMappings)
		{
			const tdm::fquat Delta = ComputeDriverJointDelta(*BoneTransforms, Mapping, NeutralJointValues.GetData(), ATTR_COUNT_PER_JOINT);

			if (Mapping.RotationX != INDEX_NONE) { RawControlBuffer[Mapping.RotationX] = Delta.x; }
			if (Mapping.RotationY != INDEX_NONE) { RawControlBuffer[Mapping.RotationY] = Delta.y; }
			if (Mapping.RotationZ != INDEX_NONE) { RawControlBuffer[Mapping.RotationZ] = Delta.z; }
			if (Mapping.RotationW != INDEX_NONE) { RawControlBuffer[Mapping.RotationW] = Delta.w; }
		}

		// Dense driver joints are guaranteed to supply all quaternion attributes.
		for (const FDriverJointMapping& Mapping : DenseDriverMappings)
		{
			const tdm::fquat Delta = ComputeDriverJointDelta(*BoneTransforms, Mapping, NeutralJointValues.GetData(), ATTR_COUNT_PER_JOINT);

			RawControlBuffer[Mapping.RotationX] = Delta.x;
			RawControlBuffer[Mapping.RotationY] = Delta.y;
			RawControlBuffer[Mapping.RotationZ] = Delta.z;
			RawControlBuffer[Mapping.RotationW] = Delta.w;
		}

		// ML mask buffer.
		if (MLMaskCurves.Num() != 0)
		{
			TArrayView<float> MaskBuffer = InRigInstance->GetMLMaskValues();

			int32 MaskIdx = 0;
			MLMaskCurves.ForEachElement([&](const UE::Anim::FCurveElementIndexed& MaskCurve)
			{
				float Value;
				if (MaskCurve.Index != INDEX_NONE && FloatCurves.TryGet(MaskCurve.Name, MLMaskCurveIndexMap[MaskIdx], Value))
				{
					MaskBuffer[MaskCurve.Index] = Value;
				}
				MaskIdx++;
			});
		}
	}

	static void RunUpdateJoints(
		const TArray<FRigLogicBoneMapping>& BoneMappings,
		const TArrayView<const float> NeutralJointValues,
		const TArrayView<const float> DeltaJointValues,
		TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms)
	{
		constexpr uint16 ATTR_COUNT_PER_JOINT = FUAFRigLogicAnimOp::ATTR_COUNT_PER_JOINT;
		const float* N = NeutralJointValues.GetData();
		const float* D = DeltaJointValues.GetData();

		for (const FRigLogicBoneMapping& Mapping : BoneMappings)
		{
			const uint16 AttrIndex = Mapping.RigLogicJointIndex * ATTR_COUNT_PER_JOINT;

			FTransform NewTransform;
			NewTransform.SetTranslation(FVector(
				N[AttrIndex + 0] + D[AttrIndex + 0],
				N[AttrIndex + 1] + D[AttrIndex + 1],
				N[AttrIndex + 2] + D[AttrIndex + 2]));
			NewTransform.SetRotation(
				FQuat(N[AttrIndex + 3], N[AttrIndex + 4], N[AttrIndex + 5], N[AttrIndex + 6]) *
				FQuat(D[AttrIndex + 3], D[AttrIndex + 4], D[AttrIndex + 5], D[AttrIndex + 6]));
			NewTransform.SetScale3D(FVector(
				N[AttrIndex + 7] + D[AttrIndex + 7],
				N[AttrIndex + 8] + D[AttrIndex + 8],
				N[AttrIndex + 9] + D[AttrIndex + 9]));

			BoneTransforms->SetValue(FAttributeSetIndex(Mapping.BoneIndex), FBoneTransformAnimationAttribute{ NewTransform });
		}
	}


	static void RunUpdateOutputCurves(
		const FCachedIndexedCurve& Curves,
		const TArrayView<const float> RigOutputs,
		const FCachedCurveIndexMap& CurveIndexMap,
		FFloatCurveAccessor& FloatCurves)
	{
		int32 CurveIdx = 0;
		Curves.ForEachElement([&](const UE::Anim::FCurveElementIndexed& Curve)
		{
			if (RigOutputs.IsValidIndex(Curve.Index))
			{
				FloatCurves.Set(Curve.Name, CurveIndexMap[CurveIdx], RigOutputs[Curve.Index]);
			}
			CurveIdx++;
		});
	}

} // namespace UE::UAF

// ---------------------------------------------------------------------------
// FUAFRigLogicAnimOp implementation
// ---------------------------------------------------------------------------

FUAFRigLogicAnimOp::FUAFRigLogicAnimOp()
	: UE::UAF::FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFRigLogicAnimOp>();
}

bool FUAFRigLogicAnimOp::InitFromPool(const UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	const FUAFAnimOpValueEvaluationContext& EvalContext = Evaluator.GetActiveEvaluationContext();
	const USkeletalMesh* SkeletalMesh = EvalContext.GetSkeletalMesh();
	if (!SkeletalMesh)
	{
		return false;
	}

	const FNamedSetSchema& NamedSet = Evaluator.GetActiveNamedSet();

	// Request pooled instance data (contains DNA context and per-LOD bone/driver mappings).
	FRigLogicModule& Module = FModuleManager::GetModuleChecked<FRigLogicModule>("RigLogicUAF");
	InstanceData = Module.DataPool.RequestData(SkeletalMesh, NamedSet);
	if (!InstanceData || !InstanceData->DNAContext.RigRuntimeContext.IsValid())
	{
		return false;
	}

	// Create the RigInstance (one per AnimOp, not pooled).
	RigInstance = MakeShareable(new FRigInstance(InstanceData->DNAContext.RigRuntimeContext->RigLogic.Get()));

	bInitialized = true;
	return true;
}

void FUAFRigLogicAnimOp::EvaluateValues(UE::UAF::FUAFAnimOpValueEvaluator& Evaluator)
{
	using namespace UE::UAF;

	// Skip evaluation if we're beyond the LOD threshold.
	if (LODThreshold != INDEX_NONE && Evaluator.GetCurrentLOD() > LODThreshold)
	{
		return;
	}

	// Lazy-init: Request pooled instance data on first evaluation.
	if (!bInitialized)
	{
		if (!InitFromPool(Evaluator))
		{
			return;
		}
	}

	const FRigLogicDNAContext& DNAContext = InstanceData->DNAContext;
	const FSharedRigRuntimeContext* RigRuntimeContext = DNAContext.RigRuntimeContext.Get();
	const FDNAIndexMapping* DNAIndexMapping = DNAContext.DNAIndexMapping.Get();
	if (!RigRuntimeContext || !DNAIndexMapping)
	{
		return;
	}

	const FRigLogic* RigLogic = RigRuntimeContext->RigLogic.Get();
	if (!RigLogic)
	{
		return;
	}

	// Pop our input pose from the evaluation stack.
	FPoseValueBundleCoWRef InputRef = Evaluator.GetEvaluationStack().Pop();

	// RigLogic drives joints and curves in place, so take write access up front
	FPoseValueBundle& Pose = FPoseValueBundle::AsMutable(InputRef);

	TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
	// A curve may live in the bound typed set or the unbound map.
	// The accessor routes each curve to whichever holds it, and lazily creates the unbound map
	// only when we first write a curve that has no bound slot.
	FFloatCurveAccessor FloatCurves = FFloatCurveAccessor::For(Pose);

	if (!BoneTransforms)
	{
		Evaluator.GetEvaluationStack().Push(MoveTemp(InputRef));
		return;
	}

	FRigInstance* CurrentRigInstance = RigInstance.Get();
	const int32 LODLevel = FMath::Clamp(Evaluator.GetCurrentLOD(), 0, (int32)DNAContext.RigRuntimeContext->VariableJointIndicesPerLOD.Num() - 1);
	const TArrayView<const float> NeutralJointValues = RigLogic->GetNeutralJointValues();

	// 1. Feed input curves and joint rotations to RigLogic.
	RunUpdateControlCurves(CurrentRigInstance,
		FloatCurves,
		DNAIndexMapping->ControlAttributeCurves,
		InstanceData->ControlCurveIndexMap,
		DNAIndexMapping->MLMaskCurves,
		InstanceData->MLMaskCurveIndexMap,
		NeutralJointValues,
		BoneTransforms,
		InstanceData->SparseDriverMappingsPerLOD[LODLevel],
		InstanceData->DenseDriverMappingsPerLOD[LODLevel]);

	// 2. Evaluate RigLogic.
	CurrentRigInstance->SetLOD(LODLevel);
	RigLogic->Calculate(CurrentRigInstance);

	// 3. Apply RigLogic outputs to bone transforms and curves, gated by rig configuration.
	const FRigLogicConfiguration& RigLogicConfig = RigLogic->GetConfiguration();

	if (RigLogicConfig.LoadJoints)
	{
		RunUpdateJoints(InstanceData->BoneMappingsPerLOD[LODLevel],
			NeutralJointValues,
			CurrentRigInstance->GetJointOutputs(),
			BoneTransforms);
	}

	if (FloatCurves.IsValid())
	{
		if (RigLogicConfig.LoadBlendShapes)
		{
			RunUpdateOutputCurves(DNAIndexMapping->MorphTargetCurvesPerLOD[LODLevel],
				CurrentRigInstance->GetBlendShapeOutputs(),
				InstanceData->MorphTargetCurveIndexMapPerLOD[LODLevel], FloatCurves);
		}
		if (RigLogicConfig.LoadAnimatedMaps)
		{
			RunUpdateOutputCurves(DNAIndexMapping->MaskMultiplierCurvesPerLOD[LODLevel],
				CurrentRigInstance->GetAnimatedMapOutputs(),
				InstanceData->MaskMultiplierCurveIndexMapPerLOD[LODLevel], FloatCurves);
		}
	}

	Evaluator.GetEvaluationStack().Push(MoveTemp(InputRef));
}
