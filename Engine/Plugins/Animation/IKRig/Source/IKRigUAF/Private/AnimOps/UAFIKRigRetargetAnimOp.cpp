// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimOps/UAFIKRigRetargetAnimOp.h"

#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"
#include "CoreGlobals.h"
#include "Engine/SkeletalMesh.h"
#include "EngineLogs.h"
#include "Graph/AnimNext_LODPose.h"
#include "ReferencePose.h"
#include "Retargeter/IKRetargeter.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/InteropUtils.h"

namespace UE::UAF
{
	namespace IKRigRetargetAnimOp::Private
	{
		// Copies values whose names exist on both sides, others keep the destination's values
		template<typename AttributeType>
		void CopyValuesByName(const FPoseValueBundle& InPose, FPoseValueBundle& OutPose)
		{
			const TBoundValueMap<AttributeType>* Input = InPose.GetBoundValueMaps().Find<AttributeType>(FAttributeMappingKey::MakeFromTo<AttributeType>());
			TBoundValueMap<AttributeType>* Output = OutPose.GetBoundValueMaps().Find<AttributeType>(FAttributeMappingKey::MakeFromTo<AttributeType>());
			if (Input == nullptr || Output == nullptr)
			{
				return;
			}

			const FTypedSetSchema& InputSet = Input->GetTypedSet();
			const FTypedSetSchema& OutputSet = Output->GetTypedSet();

			const int32 NumValues = FMath::Min(Input->Num(), InputSet.Num());
			for (int32 Index = 0; Index < NumValues; ++Index)
			{
				const FAttributeSetIndex OutputIndex = OutputSet.FindIndex(InputSet.GetName(FAttributeSetIndex(Index)));
				if (OutputIndex.IsValid())
				{
					Output->SetValue(OutputIndex, Input->GetValue(FAttributeSetIndex(Index)));
				}
			}
		}

		const FName ConstantValueName = FName("ConstantValue");

		const FPropertyBagPropertyDesc* FindVariableDesc(const FInstancedPropertyBag& InBag, FName InVariableName)
		{
			const FPropertyBagPropertyDesc* VariableDesc = InBag.FindPropertyDescByName(InVariableName);
			return VariableDesc != nullptr && VariableDesc->CachedProperty != nullptr ? VariableDesc : nullptr;
		}

		const FProperty* FindConstantProperty(const UObject* InBindableType)
		{
			const UScriptStruct* BindableStruct = Cast<UScriptStruct>(InBindableType);
			return BindableStruct != nullptr ? BindableStruct->FindPropertyByName(ConstantValueName) : nullptr;
		}

		void WriteVariableValue(const FProperty* InVariableProperty, void* InVariableValue, const FProperty* InSourceProperty, const void* InSourceValue)
		{
			if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(InVariableProperty))
			{
				if (const FBoolProperty* SourceBoolProperty = CastField<FBoolProperty>(InSourceProperty))
				{
					BoolProperty->SetPropertyValue(InVariableValue, SourceBoolProperty->GetPropertyValue(InSourceValue));
				}
			}
			else if (InVariableProperty->SameType(InSourceProperty))
			{
				InVariableProperty->CopyCompleteValue(InVariableValue, InSourceValue);
			}
			else if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(InVariableProperty))
			{
				const FNumericProperty* SourceNumericProperty = CastField<FNumericProperty>(InSourceProperty);
				if (SourceNumericProperty != nullptr && NumericProperty->IsFloatingPoint() && SourceNumericProperty->IsFloatingPoint())
				{
					NumericProperty->SetFloatingPointPropertyValue(InVariableValue, SourceNumericProperty->GetFloatingPointPropertyValue(InSourceValue));
				}
				else if (SourceNumericProperty != nullptr && NumericProperty->IsInteger() && SourceNumericProperty->IsInteger())
				{
					NumericProperty->SetIntPropertyValue(InVariableValue, SourceNumericProperty->GetSignedIntPropertyValue(InSourceValue));
				}
			}
		}

		using FResolveWriteFun = void (*)(const FBindableValueBase& InBinding, FUAFAssetInstance* InVariablesOwner, const FProperty* InSourceProperty, const FProperty* InVariableProperty, uint8* InVariableValue);

		template<typename BindableType, typename ValueType>
		void ResolveWriteTyped(const FBindableValueBase& InBinding, FUAFAssetInstance* InVariablesOwner, const FProperty* InSourceProperty, const FProperty* InVariableProperty, uint8* InVariableValue)
		{
			const ValueType Value = static_cast<const BindableType&>(InBinding).GetValue(InVariablesOwner);
			WriteVariableValue(InVariableProperty, InVariableValue, InSourceProperty, &Value);
		}

		const TMap<UScriptStruct*, FResolveWriteFun>& GetResolveWriteFunctions()
		{
			static const TMap<UScriptStruct*, FResolveWriteFun> ResolveWriteFunctions = []()
			{
				TMap<UScriptStruct*, FResolveWriteFun> Map;
				Map.Add(FBindableBool::StaticStruct(), &ResolveWriteTyped<FBindableBool, bool>);
				Map.Add(FBindableFloat::StaticStruct(), &ResolveWriteTyped<FBindableFloat, float>);
				Map.Add(FBindableDouble::StaticStruct(), &ResolveWriteTyped<FBindableDouble, double>);
				Map.Add(FBindableInt32::StaticStruct(), &ResolveWriteTyped<FBindableInt32, int32>);
				Map.Add(FBindableInt64::StaticStruct(), &ResolveWriteTyped<FBindableInt64, int64>);
				Map.Add(FBindableByte::StaticStruct(), &ResolveWriteTyped<FBindableByte, uint8>);
				Map.Add(FBindableName::StaticStruct(), &ResolveWriteTyped<FBindableName, FName>);
				Map.Add(FBindableVector::StaticStruct(), &ResolveWriteTyped<FBindableVector, FVector>);
				Map.Add(FBindableQuat::StaticStruct(), &ResolveWriteTyped<FBindableQuat, FQuat>);
				Map.Add(FBindableTransform::StaticStruct(), &ResolveWriteTyped<FBindableTransform, FTransform>);
				return Map;
			}();
			return ResolveWriteFunctions;
		}

#if WITH_EDITORONLY_DATA
		// Maps a retargeter variable to its bindable wrapper type, null when unsupported
		UScriptStruct* FindBindableType(const FPropertyBagPropertyDesc& InVariableDesc)
		{
			switch (InVariableDesc.ValueType)
			{
			case EPropertyBagPropertyType::Bool:	return FBindableBool::StaticStruct();
			case EPropertyBagPropertyType::Float:	return FBindableFloat::StaticStruct();
			case EPropertyBagPropertyType::Double:	return FBindableDouble::StaticStruct();
			case EPropertyBagPropertyType::Int32:	return FBindableInt32::StaticStruct();
			case EPropertyBagPropertyType::Int64:	return FBindableInt64::StaticStruct();
			case EPropertyBagPropertyType::Byte:	return FBindableByte::StaticStruct();
			case EPropertyBagPropertyType::Name:	return FBindableName::StaticStruct();
			case EPropertyBagPropertyType::Struct:
				if (InVariableDesc.ValueTypeObject == TBaseStructure<FVector>::Get())		return FBindableVector::StaticStruct();
				if (InVariableDesc.ValueTypeObject == TBaseStructure<FQuat>::Get())			return FBindableQuat::StaticStruct();
				if (InVariableDesc.ValueTypeObject == TBaseStructure<FTransform>::Get())	return FBindableTransform::StaticStruct();
				break;
			default:
				break;
			}

			return nullptr;
		}
#endif
	}

	FUAFIKRigRetargetAnimOp::FUAFIKRigRetargetAnimOp()
		: FUAFIKRigRetargetAnimOp(nullptr)
	{
	}

	FUAFIKRigRetargetAnimOp::FUAFIKRigRetargetAnimOp(UIKRetargeter* InRetargeter)
		: Retargeter(InRetargeter)
	{
		InitializeAs<FUAFIKRigRetargetAnimOp>();
	}

	bool FUAFIKRigRetargetAnimOp::RefreshJoinCache(
		const USkeletalMesh* InSourceMesh,
		const FReferenceSkeleton& InSourceRefSkeleton,
		const USkeletalMesh* InTargetMesh,
		const FNamedSetSchema& InSourceNamedSet,
		const FNamedSetSchema& InTargetNamedSet)
	{
		if (JoinCache.IsBuiltFor(InSourceMesh, InTargetMesh, InSourceNamedSet, InTargetNamedSet))
		{
			return !JoinCache.bBuildFailed;
		}

		const auto StampJoinCache = [this, InSourceMesh, InTargetMesh, &InSourceNamedSet, &InTargetNamedSet](bool bFailed)
		{
			JoinCache.SourceMesh = InSourceMesh;
			JoinCache.TargetMesh = InTargetMesh;
			JoinCache.SourceNamedSet = &InSourceNamedSet;
			JoinCache.TargetNamedSet = &InTargetNamedSet;
			JoinCache.bBuildFailed = bFailed;
		};

		const FTypedSetSchema* TargetBoneSet = InTargetNamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		if (TargetBoneSet == nullptr)
		{
			// No target bones to write, pass the pose through untouched
			StampJoinCache(true);
			return false;
		}

		const FTypedSetSchema* SourceBoneSet = InSourceNamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		const int32 NumSourceBones = SourceBoneSet != nullptr ? SourceBoneSet->Num() : 0;
		if (NumSourceBones == 0)
		{
			// Nothing to read from, pass the pose through untouched
			StampJoinCache(true);
			return false;
		}

		JoinCache.SourceSetToBone.Reset(NumSourceBones);
		JoinCache.SourceSetToBone.AddUninitialized(NumSourceBones);
		bool bAnySourceBoneJoined = false;
		for (int32 SetIndex = 0; SetIndex < NumSourceBones; ++SetIndex)
		{
			const int32 BoneIndex = InSourceRefSkeleton.FindBoneIndex(SourceBoneSet->GetName(FAttributeSetIndex(SetIndex)));
			JoinCache.SourceSetToBone[SetIndex] = BoneIndex;
			bAnySourceBoneJoined |= BoneIndex != INDEX_NONE;
		}

		if (!bAnySourceBoneJoined)
		{
			// Disjoint skeletons, retargeting the bind pose would destroy the incoming pose
			StampJoinCache(true);
			return false;
		}

		const FReferenceSkeleton& TargetRefSkeleton = InTargetMesh->GetRefSkeleton();
		const int32 NumTargetBones = TargetBoneSet->Num();
		JoinCache.TargetSetToBone.Reset(NumTargetBones);
		JoinCache.TargetSetToBone.AddUninitialized(NumTargetBones);
		JoinCache.TargetSetParentToBone.Reset(NumTargetBones);
		JoinCache.TargetSetParentToBone.AddUninitialized(NumTargetBones);
		for (int32 SetIndex = 0; SetIndex < NumTargetBones; ++SetIndex)
		{
			const FAttributeSetIndex BoneSetIndex(SetIndex);
			JoinCache.TargetSetToBone[SetIndex] = TargetRefSkeleton.FindBoneIndex(TargetBoneSet->GetName(BoneSetIndex));

			const FAttributeSetIndex ParentSetIndex = TargetBoneSet->GetParentIndex(BoneSetIndex);
			if (ParentSetIndex.IsValid())
			{
				const int32 ParentBoneIndex = TargetRefSkeleton.FindBoneIndex(TargetBoneSet->GetName(ParentSetIndex));
				if (ParentBoneIndex == INDEX_NONE)
				{
					// No parent global to form a local from, skip the bone and keep the input's value
					JoinCache.TargetSetToBone[SetIndex] = INDEX_NONE;
				}
				JoinCache.TargetSetParentToBone[SetIndex] = ParentBoneIndex;
			}
			else
			{
				JoinCache.TargetSetParentToBone[SetIndex] = INDEX_NONE;
			}
		}

		StampJoinCache(false);
		return true;
	}

	void FUAFIKRigRetargetAnimOp::GatherSourcePose(const FReferenceSkeleton& InSourceRefSkeleton, const FPoseValueBundle& InInputPose)
	{
		// Value bundles are skeleton-local transforms, scattered by name onto the bind pose so undriven bones stay at the bind pose.
		SourceLocalPose = InSourceRefSkeleton.GetRefBonePose();

		if (const TBoundValueMap<FBoneTransformAnimationAttribute>* SourceBones = InInputPose.FindBoneTransforms())
		{
			const int32 NumJoinedBones = FMath::Min(SourceBones->Num(), JoinCache.SourceSetToBone.Num());
			for (int32 SetIndex = 0; SetIndex < NumJoinedBones; ++SetIndex)
			{
				const int32 BoneIndex = JoinCache.SourceSetToBone[SetIndex];
				if (SourceLocalPose.IsValidIndex(BoneIndex))
				{
					SourceLocalPose[BoneIndex] = SourceBones->GetValue(FAttributeSetIndex(SetIndex)).Value;
				}
			}
		}

		// The processor works on component space poses, this reuses the scratch array's capacity
		FAnimationRuntime::FillUpComponentSpaceTransforms(InSourceRefSkeleton, SourceLocalPose, SourceGlobalPose);
	}

	void FUAFIKRigRetargetAnimOp::WriteRetargetedPose(const TArray<FTransform>& InTargetGlobalPose, FPoseValueBundle& OutPose) const
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>* OutputBones = OutPose.FindBoneTransforms();
		if (OutputBones == nullptr)
		{
			return;
		}

		const int32 NumJoinedBones = FMath::Min(OutputBones->Num(), JoinCache.TargetSetToBone.Num());
		for (int32 SetIndex = 0; SetIndex < NumJoinedBones; ++SetIndex)
		{
			const int32 BoneIndex = JoinCache.TargetSetToBone[SetIndex];
			if (!InTargetGlobalPose.IsValidIndex(BoneIndex))
			{
				continue;
			}

			// Bones without a set parent store model space.
			const int32 ParentBoneIndex = JoinCache.TargetSetParentToBone[SetIndex];
			const FTransform NewLocal = InTargetGlobalPose.IsValidIndex(ParentBoneIndex)
				? InTargetGlobalPose[BoneIndex] * InTargetGlobalPose[ParentBoneIndex].Inverse()
				: InTargetGlobalPose[BoneIndex];

			OutputBones->SetValue(FAttributeSetIndex(SetIndex), FBoneTransformAnimationAttribute{ NewLocal });
		}
	}

	void FUAFIKRigRetargetAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_IKRigRetarget, FColor::Purple);

		FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
		if (InputRef == nullptr)
		{
			return;
		}

		// IK consumes source bundle values. Prepare them before any pass-through exit.
		if (SourcePose != nullptr && SourcePose->LODPose.IsValid()
			&& &InputRef->Get() == &InputRef->Get().GetNamedSet().GetDefaultAttributeValues())
		{
			checkf(!SourcePose->LODPose.IsMeshSpaceAdditive(), TEXT("IK Rig Retarget: Expected local-space source input."));
			FPoseValueBundleStack SourceValues(InputRef->Get().GetNamedSet());
			SourceValues.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local, SourcePose->LODPose.IsAdditive()));
			ConvertBones(SourcePose->LODPose, SourceValues);
			ConvertCurves(SourcePose->Curves, SourceValues);
			*InputRef = FPoseValueBundleCoWRef::MakeFrom(MoveTemp(SourceValues));
		}

		// Empty or additive bundles pass through unretargeted, an additive delta is not a pose the IK retargeter can work on.
		if (InputRef->Get().IsEmpty() || InputRef->Get().IsAdditive())
		{
			return;
		}

		const FPoseValueBundle& InputPose = InputRef->Get();
		const FNamedSetSchema& InputNamedSet = InputPose.GetNamedSet();

		// The retargeter consumes local-space bones, anything else passes through untouched
		const FValueSpace InputSpace = InputPose.GetValueSpace();
		const bool bIsLocalSpace = InputSpace.GetType() == EValueSpaceType::Local
			|| (InputSpace.GetType() == EValueSpaceType::Mixed && InputSpace.GetMixedSpaceFlags() == EMixedSpaceFlags::None);
		if (!bIsLocalSpace)
		{
			return;
		}

		// Source topology: the mesh from the node's refreshed ref pose
		const FReferencePose* SourceRefPose = SourcePose != nullptr && SourcePose->LODPose.IsValid()
			? SourcePose->LODPose.RefPose : nullptr;
		const USkeletalMesh* SourceMesh = SourceRefPose != nullptr ? SourceRefPose->SkeletalMesh.Get() : nullptr;
		const FReferenceSkeleton* SourceRefSkeleton = SourceMesh != nullptr ? &SourceMesh->GetRefSkeleton() : nullptr;

		const FUAFAnimOpValueEvaluationContext& Context = Evaluator.GetActiveEvaluationContext();
		const USkeletalMesh* TargetMesh = Context.GetSkeletalMesh();
		const FNamedSetSchema& TargetNamedSet = Context.GetNamedSet();

		if (SourceRefSkeleton == nullptr || TargetMesh == nullptr || Retargeter == nullptr)
		{
			if (Retargeter != nullptr && SourceRefSkeleton == nullptr)
			{
				UE_CALL_ONCE([]
				{
					UE_LOGF(LogAnimation, Warning, "IK Rig Retarget: no source bind pose available on the input pose, passing through unretargeted. The value-bundle input path does not carry a source skeleton yet.");
				});
			}
			return;
		}

		// A pairing that already failed initialization is not retried until it changes
		if (FailedInitSourceMesh.Get() == SourceMesh && FailedInitTargetMesh.Get() == TargetMesh
			&& FailedInitRetargeter.Get() == Retargeter.Get() && FailedInitRetargeterVersion == Retargeter->GetVersion())
		{
			return;
		}

		// Rebuild the processor only when the pairing changes. This runs on the evaluation thread,
		// so the first frame of a new pairing pays for the whole initialization.
		if (!Processor.WasInitializedWithTheseAssets(SourceMesh, TargetMesh, Retargeter.Get()))
		{
			Profile.FillProfileWithAssetSettings(Retargeter.Get());

			FRetargetInitParameters InitParams;
			InitParams.SourceSkeletalMesh = SourceMesh;
			InitParams.TargetSkeletalMesh = TargetMesh;
			InitParams.RetargeterAsset = Retargeter.Get();
			InitParams.CustomProfile = &Profile;
			InitParams.bSuppressWarnings = false;
			Processor.Initialize(InitParams);

			if (!Processor.IsInitialized())
			{
				FailedInitSourceMesh = SourceMesh;
				FailedInitTargetMesh = TargetMesh;
				FailedInitRetargeter = Retargeter.Get();
				FailedInitRetargeterVersion = Retargeter->GetVersion();
			}
		}

		if (!Processor.IsInitialized() || !RefreshJoinCache(SourceMesh, *SourceRefSkeleton, TargetMesh, InputNamedSet, TargetNamedSet))
		{
			return;
		}

		// Bound curves take priority over unbound curves.
		InputCurveValues.Reset();
		if (const TUnboundValueMap<FFloatAnimationAttribute>* UnboundCurves = InputPose.GetUnboundValueMaps().Find<FFloatAnimationAttribute>())
		{
			for (auto It = UnboundCurves->CreateConstIterator(); It; ++It)
			{
				InputCurveValues.Add(It.GetName(), It.GetValue()->Value);
			}
		}
		if (const TBoundValueMap<FFloatAnimationAttribute>* InputCurves = InputPose.FindFloatCurves())
		{
			const FTypedSetSchema& CurveSet = InputCurves->GetTypedSet();
			const int32 NumCurves = FMath::Min(InputCurves->Num(), CurveSet.Num());
			for (int32 CurveIndex = 0; CurveIndex < NumCurves; ++CurveIndex)
			{
				const FAttributeSetIndex SetIndex(CurveIndex);
				InputCurveValues.Add(CurveSet.GetName(SetIndex), InputCurves->GetValue(SetIndex).Value);
			}
		}

		GatherSourcePose(*SourceRefSkeleton, InputPose);

		FRetargetRunParameters RunParams;
		RunParams.SourceGlobalPose = &SourceGlobalPose;
		RunParams.Profile = &Profile;
		RunParams.OverrideSetsToApply = Retargeter->GetOverrideSetsToApply();
		RunParams.Variables = RuntimeVariables.GetPropertyBagStruct() != nullptr ? &RuntimeVariables : nullptr;
		RunParams.BoundCurveValues = &InputCurveValues;
		RunParams.DeltaTime = 0.0f;
		RunParams.LOD = Evaluator.GetCurrentLOD();
		const TArray<FTransform>& TargetGlobalPose = Processor.RunRetargeter(RunParams);

		// Overwrite in place when the input already uses the target set: curves, attributes and
		// unjoined bones pass straight through, and no output bundle is built unless the input
		// is borrowed and has to be cloned first
		if (&InputNamedSet == &TargetNamedSet)
		{
			// Only write into memory we own. Clone a borrowed pose first.
			if (!InputRef->IsUnique())
			{
				*InputRef = FPoseValueBundleCoWRef::MakeCopy(*InputRef);
			}
			WriteRetargetedPose(TargetGlobalPose, InputRef->GetMutable());
			return;
		}

		// A foreign named set goes through a fresh bundle in the target set: set defaults first,
		// then input values by name, then the retargeted bones
		FPoseValueBundleStack OutputBundle(TargetNamedSet);
		OutputBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
		FPoseValueBundle& OutputPose = FPoseValueBundle::From(OutputBundle);

		using namespace IKRigRetargetAnimOp::Private;
		CopyValuesByName<FBoneTransformAnimationAttribute>(InputPose, OutputPose);
		CopyNonBoneValues(InputPose, OutputPose);
		WriteRetargetedPose(TargetGlobalPose, OutputPose);

		*InputRef = FPoseValueBundleCoWRef::MakeFrom(MoveTemp(OutputBundle));
	}

	FUAFIKRigRetargetMethodDesc::FUAFIKRigRetargetMethodDesc()
	{
		// Restrict the object picker and the variable picker to IK Retargeter assets
		IKRetargeter.SetObjectClass(UIKRetargeter::StaticClass());
	}

	void FUAFIKRigRetargetMethodDesc::EvaluateVariableBindings(const FUAFAnimGraphUpdateContext& InContext, FUAFAnimOp* InOp) const
	{
		using namespace IKRigRetargetAnimOp::Private;

		// The node only hands back the op this desc created in CreateOp
		check(InOp != nullptr && InOp->GetStruct() == FUAFIKRigRetargetAnimOp::StaticStruct());
		FUAFIKRigRetargetAnimOp* Op = static_cast<FUAFIKRigRetargetAnimOp*>(InOp);

		FUAFAssetInstance* VariablesOwner = InContext.GetVariablesOwner();

		// A variable-bound retargeter asset can change at runtime. The processor reinitializes
		// itself on the change, the asset pointer and version are part of its identity.
		if (UIKRetargeter* ResolvedRetargeter = IKRetargeter.GetValue<UIKRetargeter>(VariablesOwner))
		{
			if (Op->Retargeter.Get() != ResolvedRetargeter)
			{
				Op->Retargeter.Reset(ResolvedRetargeter);
				InitRuntimeVariables(*Op);
			}
		}
		else if (IKRetargeter.HasBinding())
		{
			UE_CALL_ONCE([this]
			{
				UE_LOGF(LogAnimation, Warning, "IK Rig Retarget: bound IKRetargeter variable '%ls' did not resolve, the pose passes through unretargeted",
					*IKRetargeter.GetBinding()->SourceVariable.GetName().ToString());
			});
		}

		if (VariableBindings.GetPropertyBagStruct() == nullptr || Op->RuntimeVariables.GetPropertyBagStruct() == nullptr)
		{
			return;
		}

		FStructView VariablesView = Op->RuntimeVariables.GetMutableValue();

		for (const FPropertyBagPropertyDesc& BindingDesc : VariableBindings.GetPropertyBagStruct()->GetPropertyDescs())
		{
			const TValueOrError<FBindableValueBase*, EPropertyBagResult> Binding = VariableBindings.GetValueStruct<FBindableValueBase>(BindingDesc);
			if (!Binding.HasValue() || !Binding.GetValue()->HasBinding())
			{
				// Constants are baked into the op's bag in CreateOp, only bound values refresh per frame
				continue;
			}

			const FPropertyBagPropertyDesc* VariableDesc = FindVariableDesc(Op->RuntimeVariables, BindingDesc.Name);
			const FProperty* ConstantProperty = FindConstantProperty(BindingDesc.ValueTypeObject);
			if (VariableDesc == nullptr || ConstantProperty == nullptr)
			{
				continue;
			}

			if (const FResolveWriteFun* ResolveWrite = GetResolveWriteFunctions().Find(Cast<UScriptStruct>(BindingDesc.ValueTypeObject)))
			{
				uint8* VariableValue = VariablesView.GetMemory() + VariableDesc->CachedProperty->GetOffset_ForInternal();
				(*ResolveWrite)(*Binding.GetValue(), VariablesOwner, ConstantProperty, VariableDesc->CachedProperty, VariableValue);
			}
		}
	}

	TUniquePtr<FUAFRetargetAnimOp> FUAFIKRigRetargetMethodDesc::CreateOp() const
	{
		// No retargeter selects plain remapping.
		UIKRetargeter* ResolvedRetargeter = IKRetargeter.GetValue<UIKRetargeter>(nullptr);
		if (ResolvedRetargeter == nullptr && !IKRetargeter.HasBinding())
		{
			return nullptr;
		}

		TUniquePtr<FUAFIKRigRetargetAnimOp> Op = MakeUnique<FUAFIKRigRetargetAnimOp>(ResolvedRetargeter);
		InitRuntimeVariables(*Op);
		return Op;
	}

	void FUAFIKRigRetargetMethodDesc::InitRuntimeVariables(FUAFIKRigRetargetAnimOp& InOp) const
	{
		using namespace IKRigRetargetAnimOp::Private;

		// No asset yet (bound retargeter that has not resolved), nothing to expose
		if (!InOp.Retargeter.IsValid())
		{
			InOp.RuntimeVariables.Reset();
			return;
		}

		// Copy the asset's variables (layout and current values), then bake the constants edited
		// on the node over them. Bound values refresh per frame in EvaluateVariableBindings.
		InOp.RuntimeVariables = InOp.Retargeter->GetVariables().Bag;
		const UPropertyBag* BindingsStruct = VariableBindings.GetPropertyBagStruct();
		if (BindingsStruct != nullptr && InOp.RuntimeVariables.GetPropertyBagStruct() != nullptr)
		{
			FStructView VariablesView = InOp.RuntimeVariables.GetMutableValue();

			for (const FPropertyBagPropertyDesc& BindingDesc : BindingsStruct->GetPropertyDescs())
			{
				const FPropertyBagPropertyDesc* VariableDesc = FindVariableDesc(InOp.RuntimeVariables, BindingDesc.Name);
				const TValueOrError<FBindableValueBase*, EPropertyBagResult> Binding = VariableBindings.GetValueStruct<FBindableValueBase>(BindingDesc);
				const FProperty* ConstantProperty = FindConstantProperty(BindingDesc.ValueTypeObject);
				if (VariableDesc == nullptr || !Binding.HasValue() || ConstantProperty == nullptr)
				{
					continue;
				}

				const uint8* ConstantValue = reinterpret_cast<const uint8*>(Binding.GetValue()) + ConstantProperty->GetOffset_ForInternal();
				uint8* VariableValue = VariablesView.GetMemory() + VariableDesc->CachedProperty->GetOffset_ForInternal();
				WriteVariableValue(VariableDesc->CachedProperty, VariableValue, ConstantProperty, ConstantValue);
			}
		}
	}

#if WITH_EDITORONLY_DATA
	void FUAFIKRigRetargetMethodDesc::RefreshVariableBindings()
	{
		using namespace IKRigRetargetAnimOp::Private;

		// Creates new UPropertyBag layouts, keep bag creation on the game thread
		ensureMsgf(IsInGameThread(), TEXT("RefreshVariableBindings must run on the game thread"));

		// The editor refreshes from the constant. A purely variable-bound retargeter has no known
		// asset at edit time, so its variable bindings stay empty until a constant is set
		UIKRetargeter* Asset = Cast<UIKRetargeter>(IKRetargeter.GetConstantValue());
		if (Asset != nullptr && Asset->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad))
		{
			// Mid-load the asset's variables are not serialized yet. Keep the saved bindings,
			// they were rebuilt against this same asset when the node was saved.
			return;
		}

		const UPropertyBag* AssetBagStruct = Asset != nullptr ? Asset->GetVariables().Bag.GetPropertyBagStruct() : nullptr;
		if (AssetBagStruct == nullptr)
		{
			VariableBindings.Reset();
			return;
		}

		// Remember which variables already exist so their bindings and edited values survive
		TMap<FName, const UObject*> ExistingVariables;
		if (const UPropertyBag* OldBindingsStruct = VariableBindings.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& OldDesc : OldBindingsStruct->GetPropertyDescs())
			{
				ExistingVariables.Add(OldDesc.Name, OldDesc.ValueTypeObject);
			}
		}

		TArray<FPropertyBagPropertyDesc> NewProperties;
		for (const FPropertyBagPropertyDesc& VariableDesc : AssetBagStruct->GetPropertyDescs())
		{
			if (UScriptStruct* BindableType = FindBindableType(VariableDesc))
			{
				NewProperties.Add(FPropertyBagPropertyDesc(FInstancedPropertyBag::SanitizePropertyName(VariableDesc.Name), EPropertyBagPropertyType::Struct, BindableType));
			}
		}

		FInstancedPropertyBag NewBindings;
		NewBindings.AddProperties(NewProperties);
		VariableBindings.MigrateToNewBagInstance(NewBindings);

		// Initialize the constants of newly added variables with the asset's current values
		const FInstancedPropertyBag& AssetBag = Asset->GetVariables().Bag;
		FStructView BindingsView = VariableBindings.GetMutableValue();
		for (const FPropertyBagPropertyDesc& BindingDesc : VariableBindings.GetPropertyBagStruct()->GetPropertyDescs())
		{
			const UObject* const* ExistingType = ExistingVariables.Find(BindingDesc.Name);
			if (ExistingType != nullptr && *ExistingType == BindingDesc.ValueTypeObject)
			{
				continue;
			}

			const FPropertyBagPropertyDesc* AssetDesc = FindVariableDesc(AssetBag, BindingDesc.Name);
			const FProperty* ConstantProperty = FindConstantProperty(BindingDesc.ValueTypeObject);
			if (AssetDesc == nullptr || ConstantProperty == nullptr)
			{
				continue;
			}

			uint8* BindingValue = BindingsView.GetMemory() + BindingDesc.CachedProperty->GetOffset_ForInternal();
			uint8* ConstantValue = BindingValue + ConstantProperty->GetOffset_ForInternal();
			const uint8* AssetValue = AssetBag.GetValue().GetMemory() + AssetDesc->CachedProperty->GetOffset_ForInternal();
			WriteVariableValue(ConstantProperty, ConstantValue, AssetDesc->CachedProperty, AssetValue);
		}
	}

	void FUAFIKRigRetargetMethodDesc::PostSerialize(const FArchive& Ar)
	{
		if (Ar.IsLoading())
		{
			RefreshVariableBindings();
		}
	}

	bool FUAFIKRigRetargetMethodDesc::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
	{
		// Import through the default path (native overrides disabled to avoid recursing back into
		// this function), then rebuild the bindings for the imported asset
		const bool bAllowNativeOverride = false;
		const TCHAR* Result = StaticStruct()->ImportText(Buffer, this, Parent, PortFlags, ErrorText, StaticStruct()->GetName(), bAllowNativeOverride);

		RefreshVariableBindings();

		return Result != nullptr;
	}
#endif
} // namespace UE::UAF
