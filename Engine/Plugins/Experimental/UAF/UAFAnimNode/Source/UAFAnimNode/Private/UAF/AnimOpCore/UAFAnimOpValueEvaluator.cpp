// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"

#include "HAL/IConsoleManager.h"
#include "Logging/StructuredLog.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/ValueRuntime/ValueRuntimeRegistry.h"

namespace UE::UAF
{
	namespace Private
	{
		int32 GForceBoneTransformType = -1;
		static FAutoConsoleVariableRef CVar_ForceBoneTransformType(TEXT("UAF.ForceBoneTransformType"), GForceBoneTransformType, TEXT("Forces the UAF bone transform type. [-1: Default (VQVd), 0: VQSf, 1: VQSd, 2: VQVf, 3: VQVd]"));

#if UE_UAF_VALIDATE_MAPPED_VALUES
		bool GValidateAnimOpOutput = true;
		static FAutoConsoleVariableRef CVar_ValidateAnimOpOutput(TEXT("UAF.ValidateAnimOpOutput"), GValidateAnimOpOutput, TEXT("Checks the output of each AnimOp for NaN and non-normalized rotations. Only available in development builds. [0: Off, 1: On]"));

		// Returns whether the last AnimOp that a list evaluates declares that it produces unnormalized rotations
		static bool EndsWithUnnormalizedRotations(const FUAFAnimOpListBase& List)
		{
			TArray<const FUAFAnimOp*, TInlineAllocator<16>> AnimOps;
			List.GetAnimOps(AnimOps);

			if (AnimOps.IsEmpty())
			{
				return false;
			}

			const FUAFAnimOp* LastAnimOp = AnimOps.Last();
			if (LastAnimOp->GetStruct()->IsChildOf(FUAFAnimOpListBase::StaticStruct()))
			{
				return EndsWithUnnormalizedRotations(*static_cast<const FUAFAnimOpListBase*>(LastAnimOp));
			}

			return LastAnimOp->ProducesUnnormalizedRotations();
		}
#endif
	}

	const FUAFStackName VALUE_STACK_NAME = FName("Value Stack");

	TOptional<FUAFAnimOpValueEvaluationContext> FUAFAnimOpValueEvaluationContext::Create(TNonNullPtr<const UAbstractSkeletonSetBinding> InSetBinding, TNonNullPtr<const UAbstractSkeletonLabelBinding> InLabelBinding, const USkeletalMesh* InSkeletalMesh, FName InSetName)
	{
		const UUAFAttributeSchema* InAttributeSchema = InSetBinding->GetOrAddAttributeSchema(InSkeletalMesh);
		if (InAttributeSchema == nullptr)
		{
			// This binding has no schema for this skeletal mesh
			return {};
		}

		const FNamedSetSchema* InNamedSet = InAttributeSchema->FindNamedSet(InSetName);
		if (InNamedSet == nullptr)
		{
			// This schema has no set with this name
			return {};
		}

		return FUAFAnimOpValueEvaluationContext(InSetBinding, InLabelBinding, InSkeletalMesh, InAttributeSchema, InNamedSet);
	}

	FUAFAnimOpValueEvaluationContext::FUAFAnimOpValueEvaluationContext(TNonNullPtr<const UAbstractSkeletonSetBinding> InSetBinding, TNonNullPtr<const UAbstractSkeletonLabelBinding> InLabelBinding, const USkeletalMesh* InSkeletalMesh, TNonNullPtr<const UUAFAttributeSchema> InAttributeSchema, TNonNullPtr<const FNamedSetSchema> InNamedSet)
		: SetBinding(InSetBinding)
		, LabelBinding(InLabelBinding)
		, SkeletalMesh(InSkeletalMesh)
		, Skeleton(InSetBinding->GetSkeleton())
		, AttributeSchema(InAttributeSchema)
		, NamedSet(InNamedSet)
		, DefaultAttributeValues(&InNamedSet->GetDefaultAttributeValues())
	{
	}

	bool FUAFAnimOpValueEvaluationContext::SetNamedSet(FName InSetName)
	{
		const FNamedSetSchema* InNamedSet = AttributeSchema->FindNamedSet(InSetName);
		if (InNamedSet == nullptr)
		{
			// Named set not found
			return false;
		}

		NamedSet = InNamedSet;
		DefaultAttributeValues = &NamedSet->GetDefaultAttributeValues();
		return true;
	}

	FAttributeBindingIndex FUAFAnimOpValueEvaluationContext::ResolveLabel(const FUAFLabelBinding& InLabelBinding) const
	{
		// TODO: Should be verified at compile-time and asserted here
		TOptional<FAbstractSkeleton_LabelBinding> BindingDesc = LabelBinding->FindBinding(InLabelBinding.LabelReference);
		if (!BindingDesc.IsSet())
		{
			return FAttributeBindingIndex();
		}
		
		// TODO: Should be verified at compile-time and asserted here
		if (InLabelBinding.LabelRequiredType != BindingDesc->Label.FindType())
		{
			return FAttributeBindingIndex();
		}
		
		const UScriptStruct* LabelType = InLabelBinding.LabelRequiredType;
		// TODO: Const-ify args to FindTypedSet
		const FTypedSetSchema* TypedSet = NamedSet->FindTypedSet(const_cast<UScriptStruct*>(LabelType));
		if (TypedSet == nullptr)
		{
			return FAttributeBindingIndex();
		}
		
		return TypedSet->FindBindingIndex(BindingDesc->AttributeName);
	}

	FUAFAnimOpValueEvaluator::FUAFAnimOpValueEvaluator(UObject* InHostObject, FUAFAnimOpValueEvaluationContext&& RootContext, int32 InCurrentLOD)
		: FUAFAnimOpEvaluator(InHostObject)
		, EvaluationStack(VALUE_STACK_NAME)
		, ValueTransformerMap(FValueRuntimeRegistry::Get().GetTransformerMap())
		, CurrentLOD(InCurrentLOD)
	{
		EBoneTransformType BoneTransformType = DEFAULT_BONE_TRANSFORM_TYPE;
		switch (Private::GForceBoneTransformType)
		{
		case 0:
			BoneTransformType = EBoneTransformType::VQSf;
			break;
		case 1:
			BoneTransformType = EBoneTransformType::VQSd;
			break;
		case 2:
			BoneTransformType = EBoneTransformType::VQVf;
			break;
		case 3:
			BoneTransformType = EBoneTransformType::VQVd;
			break;
		default:
			BoneTransformType = DEFAULT_BONE_TRANSFORM_TYPE;
			break;
		}
		RootContext.SetBoneTransformType(BoneTransformType);

		EvaluationContextStack.Push(MoveTemp(RootContext));
	}

	const FUAFAnimOpValueEvaluationContext& FUAFAnimOpValueEvaluator::GetActiveEvaluationContext() const
	{
		return EvaluationContextStack.Last();
	}

	const FNamedSetSchema& FUAFAnimOpValueEvaluator::GetActiveNamedSet() const
	{
		return EvaluationContextStack.Last().GetNamedSet();
	}

	bool FUAFAnimOpValueEvaluator::PushEvaluationContext(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding, TNonNullPtr<const UAbstractSkeletonLabelBinding> LabelBinding, const USkeletalMesh* SkeletalMesh, FName SetName)
	{
		TOptional<FUAFAnimOpValueEvaluationContext> NewContext = FUAFAnimOpValueEvaluationContext::Create(SetBinding, LabelBinding, SkeletalMesh, SetName);
		if (!NewContext.IsSet())
		{
			// Failed to find the named set in the specified binding
			return false;
		}

		NewContext->SetBoneTransformType(EvaluationContextStack.Last().GetBoneTransformType());

		EvaluationContextStack.Push(MoveTemp(*NewContext));
		return true;
	}

	bool FUAFAnimOpValueEvaluator::PushEvaluationContext(FName SetName)
	{
		// Copy the currently active context
		FUAFAnimOpValueEvaluationContext NewContext = EvaluationContextStack.Last();
		if (NewContext.SetNamedSet(SetName))
		{
			EvaluationContextStack.Push(MoveTemp(NewContext));
			return true;
		}

		// Failed to find the named set in our currently active binding
		return false;
	}

	void FUAFAnimOpValueEvaluator::PushEvaluationContext(EBoneTransformType TransformType)
	{
		// Copy the currently active context
		FUAFAnimOpValueEvaluationContext NewContext = EvaluationContextStack.Last();
		NewContext.SetBoneTransformType(TransformType);

		EvaluationContextStack.Push(MoveTemp(NewContext));
	}

	bool FUAFAnimOpValueEvaluator::PopEvaluationContext()
	{
		if (EvaluationContextStack.Num() > 1)
		{
			EvaluationContextStack.Pop(EAllowShrinking::No);
			return true;
		}

		// Cannot pop an entry from an empty stack or the last entry
		return false;
	}

	void FUAFAnimOpValueEvaluator::CachePose(const FUAFCachedPoseKey& InKey, FPoseValueBundleCoWRef&& Value)
	{
		if (CachedPoses.Contains(InKey))
		{
			// For now, we only allow writing to a cached pose once per eval pass - if an entry under that key already exists we emit a warning.
			// If we identify a genuine use case to allow multi-writes to the same cached pose key within a frame we can revisit this limitation
			UE_LOGFMT(LogAnimation, Warning, "Cached pose {PoseKey} has already been written during this evaluation pass. Subsequent writes are ignored.", InKey.ToString());
		}
		else
		{
			CachedPoses.Emplace(InKey, MoveTemp(Value));
		}
	}

	const FPoseValueBundleCoWRef* FUAFAnimOpValueEvaluator::FindCachedPose(const FUAFCachedPoseKey& InKey) const
	{
		return CachedPoses.Find(InKey);
	}

#if UE_UAF_VALIDATE_MAPPED_VALUES
	void FUAFAnimOpValueEvaluator::ValidateAnimOpOutput(const FUAFAnimOp& AnimOp)
	{
		if (!Private::GValidateAnimOpOutput || FirstInvalidAnimOp != nullptr || EvaluationStack.IsEmpty())
		{
			// Disabled, already reported, or nothing to validate
			return;
		}

		if (!AnimOp.HasEvaluateValues())
		{
			// This AnimOp does not change values
			return;
		}

		// A list validates each AnimOp it contains, so its output was validated with its last AnimOp
		// The exception is a list that ends on a partial result: the AnimOps that follow the list expect normalized rotations
		if (AnimOp.GetStruct()->IsChildOf(FUAFAnimOpListBase::StaticStruct()) &&
			!Private::EndsWithUnnormalizedRotations(static_cast<const FUAFAnimOpListBase&>(AnimOp)))
		{
			return;
		}

		const FPoseValueBundle& Output = EvaluationStack.Peek()->Get();
		if (Output.IsEmpty())
		{
			return;
		}

		const Transformers::EValidateRotations ValidateRotations = AnimOp.ProducesUnnormalizedRotations()
			? Transformers::EValidateRotations::AllowUnnormalized
			: Transformers::EValidateRotations::MustBeNormalized;

		if (!Transformers::FValidate::Apply(ValueTransformerMap, Output, ValidateRotations))
		{
			FirstInvalidAnimOp = &AnimOp;
			ensureMsgf(false, TEXT("AnimOp (%s) produced invalid values (NaN or non-normalized rotations), see the log for details."), *AnimOp.GetStruct()->GetName());
		}
	}
#endif
}
