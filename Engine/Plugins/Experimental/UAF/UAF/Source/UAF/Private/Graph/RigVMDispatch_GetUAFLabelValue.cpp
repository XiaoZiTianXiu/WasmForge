// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/RigVMDispatch_GetUAFLabelValue.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "Graph/AnimNext_LODPose.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFAbstractSkeletonBindingComponent.h"
#include "ReferencePose.h"
#include "RigVMCore/RigVMRegistry.h"
#include "RigVMCore/RigVMStruct.h"
#include "Script/UAFAssetContextData.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMDispatch_GetUAFLabelValue)

FRigVMDispatch_GetUAFLabelValue::FRigVMDispatch_GetUAFLabelValue()
{
	FactoryScriptStruct = StaticStruct();
}

UScriptStruct* FRigVMDispatch_GetUAFLabelValue::GetBindingStruct() const
{
	return FUAFLabelBinding::StaticStruct();
}

const UScriptStruct* FRigVMDispatch_GetUAFLabelValue::GetAttributeType() const
{
	return nullptr;
}

TRigVMTypeIndex FRigVMDispatch_GetUAFLabelValue::GetValueTypeIndex(FRigVMRegistryHandle& InRegistry) const
{
	return GetValueTypeIndexForAttributeType(GetAttributeType(), InRegistry);
}

TRigVMTypeIndex FRigVMDispatch_GetUAFLabelValue::GetValueTypeIndexForAttributeType(const UScriptStruct* InAttributeType, FRigVMRegistryHandle& InRegistry)
{
	if (InAttributeType == nullptr)
	{
		return INDEX_NONE;
	}

	// Bone-transform AND plain transform labels both surface as an FTransform output.
	if (InAttributeType == FBoneTransformAnimationAttribute::StaticStruct() || InAttributeType == FTransformAnimationAttribute::StaticStruct())
	{
		return InRegistry->FindOrAddType_NoLock(FRigVMTemplateArgumentType(TBaseStructure<FTransform>::Get()));
	}
	if (InAttributeType == FFloatAnimationAttribute::StaticStruct())
	{
		return RigVMTypeUtils::TypeIndex::Float;
	}
	if (InAttributeType == FVectorAnimationAttribute::StaticStruct())
	{
		return InRegistry->FindOrAddType_NoLock(FRigVMTemplateArgumentType(TBaseStructure<FVector>::Get()));
	}
	if (InAttributeType == FQuaternionAnimationAttribute::StaticStruct())
	{
		return InRegistry->FindOrAddType_NoLock(FRigVMTemplateArgumentType(TBaseStructure<FQuat>::Get()));
	}
	if (InAttributeType == FIntegerAnimationAttribute::StaticStruct())
	{
		return RigVMTypeUtils::TypeIndex::Int32;
	}
	return INDEX_NONE;
}

FName FRigVMDispatch_GetUAFLabelValue::GetArgumentNameForOperandIndex(int32 InOperandIndex, int32 InTotalOperands, FRigVMRegistryHandle& InRegistry) const
{
	static const FName ArgumentNames[] =
	{
		BindingName,
		InputBundleName,
		ValueName,
	};
	// The operand count comes from the asset; an unexpected one is reported by validation, not asserted here.
	if(InTotalOperands != UE_ARRAY_COUNT(ArgumentNames) || InOperandIndex < 0 || InOperandIndex >= InTotalOperands)
	{
		return NAME_None;
	}
	return ArgumentNames[InOperandIndex];
}

const TArray<FRigVMTemplateArgumentInfo>& FRigVMDispatch_GetUAFLabelValue::GetArgumentInfos(FRigVMRegistryHandle& InRegistry) const
{
	if (CachedArgumentInfos.IsEmpty())
	{
		// Pins are fixed per variant: Binding = the subtype, InputBundle = a value bundle (the pose to resolve
		// against), Value = the subtype's attribute type.
		const TRigVMTypeIndex BindingTypeIndex = InRegistry->FindOrAddType_NoLock(FRigVMTemplateArgumentType(GetBindingStruct()));
		const TRigVMTypeIndex ValueBundleTypeIndex = InRegistry->FindOrAddType_NoLock(FRigVMTemplateArgumentType(FUAFValueBundle::StaticStruct()));
		CachedArgumentInfos.Emplace(BindingName, ERigVMPinDirection::Input, BindingTypeIndex);
		CachedArgumentInfos.Emplace(InputBundleName, ERigVMPinDirection::Input, ValueBundleTypeIndex);
		CachedArgumentInfos.Emplace(ValueName, ERigVMPinDirection::Output, GetValueTypeIndex(InRegistry));
	}
	return CachedArgumentInfos;
}

TArray<FRigVMExecuteArgument>& FRigVMDispatch_GetUAFLabelValue::GetExecuteArguments_Impl(const FRigVMDispatchContext& InContext) const
{
	static TArray<FRigVMExecuteArgument> Arguments = { { ExecuteContextName, ERigVMPinDirection::IO } };
	return Arguments;
}

FRigVMTemplateTypeMap FRigVMDispatch_GetUAFLabelValue::OnNewArgumentType(const FName& InArgumentName, TRigVMTypeIndex InTypeIndex, FRigVMRegistryHandle& InRegistry) const
{
	FRigVMTemplateTypeMap Types;
	Types.Add(BindingName, InRegistry->FindOrAddType_NoLock(FRigVMTemplateArgumentType(GetBindingStruct())));
	Types.Add(InputBundleName, InRegistry->FindOrAddType_NoLock(FRigVMTemplateArgumentType(FUAFValueBundle::StaticStruct())));
	Types.Add(ValueName, GetValueTypeIndex(InRegistry));
	return Types;
}

bool FRigVMDispatch_GetUAFLabelValue::ResolveLabelContext(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FLabelReadContext& OutContext)
{
	using namespace UE::UAF;

	// Operands:
	// [0] Binding (FUAFLabelBinding, input)
	// [1] InputBundle (FUAFValueBundle, input)
	// [2] Value (resolved type, output)
	OutContext.Binding = reinterpret_cast<const FUAFLabelBinding*>(Handles[0].GetInputData());
	const FUAFValueBundle& InputBundle = *reinterpret_cast<const FUAFValueBundle*>(Handles[1].GetInputData());
	OutContext.ValueAddress = Handles[2].GetOutputData();
	if (OutContext.ValueAddress == nullptr)
	{
		return false;
	}

	// Resolve against the InputBundle pose
	if (const IVirtualValueBundle* Impl = InputBundle.GetImpl())
	{
		OutContext.Pose = Impl->GetLODPose();
	}

	if (OutContext.Pose == nullptr)
	{
		ensureMsgf(false, TEXT("FRigVMDispatch_GetUAFLabelValue: no pose to resolve against. Wire the InputBundle input (e.g. a Run Anim Node result). Leaving output default."));
		return false;
	}

	const FAnimNextExecuteContext& UAFContext = InContext.GetPublicDataSafe<FAnimNextExecuteContext>();
	const FUAFAssetContextData& AssetContextData = UAFContext.GetContextData<FUAFAssetContextData>();
	if (FAnimNextModuleInstance* SystemInstance = AssetContextData.GetInstance().GetRootInstance())
	{
		if (const FUAFAbstractSkeletonBindingComponent* BindingComponent = SystemInstance->TryGetComponent<FUAFAbstractSkeletonBindingComponent>())
		{
			OutContext.SkeletonLabelBinding = BindingComponent->GetLabelBinding();
		}
	}

	return true;
}

bool FRigVMDispatch_GetUAFLabelValue::ResolveAttributeName(const FLabelReadContext& InContext, FName& OutAttributeName)
{
	OutAttributeName = InContext.SkeletonLabelBinding != nullptr ? InContext.SkeletonLabelBinding->ResolveAttributeName(InContext.Binding->LabelReference) : NAME_None;
	if (OutAttributeName.IsNone())
	{
		ensureMsgf(false, TEXT("FRigVMDispatch_GetUAFLabelValue: label did not resolve to an attribute name (ensure the graph ran with a label binding that binds this label). Leaving output default."));
		return false;
	}
	return true;
}

void FRigVMDispatch_GetUAFLabelValue::ExecuteBoneTransform(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches)
{
	FLabelReadContext Context;
	if (!ResolveLabelContext(InContext, Handles, Context))
	{
		return;
	}

	FUAFBoneTransformLabelBinding BoneBinding;
	BoneBinding.LabelReference = Context.Binding->LabelReference;

	FTransform Value = FTransform::Identity;
	if (!UE::UAF::AbstractSkeleton::FUtils::GetComponentSpaceTransform(BoneBinding, Context.SkeletonLabelBinding, Context.Pose, Value))
	{
		ensureMsgf(false, TEXT("FRigVMDispatch_GetUAFLabelValue: bone-transform label did not resolve off the live pose (ensure the graph ran with a label binding that binds this label). Returning identity."));
	}
	*reinterpret_cast<FTransform*>(Context.ValueAddress) = Value;
}

void FRigVMDispatch_GetUAFLabelValue::ExecuteTransform(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches)
{
	FLabelReadContext Context;
	FName AttributeName;
	if (!ResolveLabelContext(InContext, Handles, Context) || !ResolveAttributeName(Context, AttributeName))
	{
		return;
	}

	const UE::Anim::FAttributeId AttributeId(AttributeName, FCompactPoseBoneIndex(0));
	const FTransformAnimationAttribute* Attribute = Context.Pose->Attributes.Find<FTransformAnimationAttribute>(AttributeId);
	ensureMsgf(Attribute != nullptr, TEXT("FRigVMDispatch_GetUAFLabelValue: transform label '%s' not present on the output pose. Returning identity."), *AttributeName.ToString());
	*reinterpret_cast<FTransform*>(Context.ValueAddress) = Attribute != nullptr ? Attribute->Value : FTransform::Identity;
}

void FRigVMDispatch_GetUAFLabelValue::ExecuteFloat(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches)
{
	FLabelReadContext Context;
	FName AttributeName;
	if (!ResolveLabelContext(InContext, Handles, Context) || !ResolveAttributeName(Context, AttributeName))
	{
		return;
	}

	// Float labels are stored as a pose curve, not as an animation attribute.
	bool bHasCurve = false;
	const float Value = Context.Pose->Curves.Get(AttributeName, bHasCurve, 0.0f);
	ensureMsgf(bHasCurve, TEXT("FRigVMDispatch_GetUAFLabelValue: float label '%s' has no curve on the output pose. Returning 0."), *AttributeName.ToString());
	*reinterpret_cast<float*>(Context.ValueAddress) = Value;
}

void FRigVMDispatch_GetUAFLabelValue::ExecuteVector(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches)
{
	FLabelReadContext Context;
	FName AttributeName;
	if (!ResolveLabelContext(InContext, Handles, Context) || !ResolveAttributeName(Context, AttributeName))
	{
		return;
	}

	const UE::Anim::FAttributeId AttributeId(AttributeName, FCompactPoseBoneIndex(0));
	const FVectorAnimationAttribute* Attribute = Context.Pose->Attributes.Find<FVectorAnimationAttribute>(AttributeId);
	ensureMsgf(Attribute != nullptr, TEXT("FRigVMDispatch_GetUAFLabelValue: vector label '%s' not present on the output pose. Returning zero vector."), *AttributeName.ToString());
	*reinterpret_cast<FVector*>(Context.ValueAddress) = Attribute != nullptr ? Attribute->Value : FVector::ZeroVector;
}

void FRigVMDispatch_GetUAFLabelValue::ExecuteQuaternion(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches)
{
	FLabelReadContext Context;
	FName AttributeName;
	if (!ResolveLabelContext(InContext, Handles, Context) || !ResolveAttributeName(Context, AttributeName))
	{
		return;
	}

	const UE::Anim::FAttributeId AttributeId(AttributeName, FCompactPoseBoneIndex(0));
	const FQuaternionAnimationAttribute* Attribute = Context.Pose->Attributes.Find<FQuaternionAnimationAttribute>(AttributeId);
	ensureMsgf(Attribute != nullptr, TEXT("FRigVMDispatch_GetUAFLabelValue: quaternion label '%s' not present on the output pose. Returning identity."), *AttributeName.ToString());
	*reinterpret_cast<FQuat*>(Context.ValueAddress) = Attribute != nullptr ? Attribute->Value : FQuat::Identity;
}

void FRigVMDispatch_GetUAFLabelValue::ExecuteInteger(FRigVMExtendedExecuteContext& InContext, FRigVMMemoryHandleArray Handles, FRigVMPredicateBranchArray RigVMBranches)
{
	FLabelReadContext Context;
	FName AttributeName;
	if (!ResolveLabelContext(InContext, Handles, Context) || !ResolveAttributeName(Context, AttributeName))
	{
		return;
	}

	const UE::Anim::FAttributeId AttributeId(AttributeName, FCompactPoseBoneIndex(0));
	const FIntegerAnimationAttribute* Attribute = Context.Pose->Attributes.Find<FIntegerAnimationAttribute>(AttributeId);
	ensureMsgf(Attribute != nullptr, TEXT("FRigVMDispatch_GetUAFLabelValue: integer label '%s' not present on the output pose. Returning 0."), *AttributeName.ToString());
	*reinterpret_cast<int32*>(Context.ValueAddress) = Attribute != nullptr ? Attribute->Value : 0;
}
