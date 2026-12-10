// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_UAFLabel.h"

#include "Animation/AttributesRuntime.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Rigs/RigHierarchy.h"
#include "UAFInputPoseValueBundleDataSource.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "Units/RigUnitContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_UAFLabel)

namespace UE::UAF::ControlRig::Private
{
	// Returns the data source the UAF control rig anim op pipes the current evaluation's pose and bindings through.
	static UUAFInputPoseValueBundleDataSource* GetInputPoseDataSource(const FControlRigExecuteContext& ExecuteContext)
	{
		return ExecuteContext.UnitContext.RequestDataSource<UUAFInputPoseValueBundleDataSource>(UUAFInputPoseValueBundleDataSource::GetKey());
	}

	static bool IsLabelTypeCompatible(const FUAFLabelBinding& LabelReferenceBinding)
	{
		return LabelReferenceBinding.LabelRequiredType == LabelReferenceBinding.LabelReference.FindType();
	}

	// An attribute a label resolved to within the evaluation's active set.
	struct FActiveSetAttribute
	{
		FName Name;
		const FTypedSetSchema* TypedSet = nullptr;
		FAttributeSetIndex SetIndex;

		bool IsValid() const { return SetIndex.IsValid(); }
	};

	// Resolves a label to its attribute in the active set, warning if the label names an attribute outside that set.
	static FActiveSetAttribute ResolveActiveSetAttribute(const FControlRigExecuteContext& ExecuteContext, const FUAFLabelBinding& LabelReferenceBinding)
	{
		if (!IsLabelTypeCompatible(LabelReferenceBinding))
		{
			return FActiveSetAttribute();
		}

		const UUAFInputPoseValueBundleDataSource* InputPoseDataSource = GetInputPoseDataSource(ExecuteContext);
		if (!InputPoseDataSource)
		{
			return FActiveSetAttribute();
		}

		const UAbstractSkeletonLabelBinding* LabelBinding = InputPoseDataSource->GetLabelBinding();
		if (!LabelBinding)
		{
			return FActiveSetAttribute();
		}

		const FName AttributeName = LabelBinding->ResolveAttributeName(LabelReferenceBinding.LabelReference);
		if (AttributeName.IsNone())
		{
			return FActiveSetAttribute();
		}

		const FNamedSetSchema* NamedSet = InputPoseDataSource->GetActiveNamedSet();
		if (!NamedSet)
		{
			return FActiveSetAttribute();
		}

		const UScriptStruct* LabelType = LabelReferenceBinding.LabelRequiredType;
		// TODO: Const-ify args to FindTypedSet
		const FTypedSetSchema* TypedSet = NamedSet->FindTypedSet(const_cast<UScriptStruct*>(LabelType));
		if (!TypedSet)
		{
			return FActiveSetAttribute();
		}

		// FindIndex is scoped to the active set's own members, unlike FindBindingIndex which searches the binding data.
		const FAttributeSetIndex SetIndex = TypedSet->FindIndex(AttributeName);
		if (!SetIndex.IsValid())
		{
			UE_CONTROLRIG_RIGUNIT_REPORT_WARNING(TEXT("Label resolves to attribute '%s', which is not in the active set '%s'."),
				*AttributeName.ToString(),
				*NamedSet->GetName().ToString());
			return FActiveSetAttribute();
		}

		return FActiveSetAttribute{ AttributeName, TypedSet, SetIndex };
	}

	template<typename BindingType, typename ValueType>
	static bool FindLabelAttributeValue(const FControlRigExecuteContext& ExecuteContext, const BindingType& LabelReferenceBinding, ValueType& OutValue)
	{
		using AttributeType = typename BindingType::FAttributeType;

		const FActiveSetAttribute ActiveAttribute = ResolveActiveSetAttribute(ExecuteContext, LabelReferenceBinding);
		if (!ActiveAttribute.IsValid())
		{
			return false;
		}

		const FAttributeBindingIndex BindingIndex = ActiveAttribute.TypedSet->GetBindingIndex(ActiveAttribute.SetIndex);

		UUAFInputPoseValueBundleDataSource* InputPoseDataSource = GetInputPoseDataSource(ExecuteContext);
		if (!InputPoseDataSource)
		{
			return false;
		}

		UE::UAF::FPoseValueBundle* Pose = InputPoseDataSource->GetPoseValueBundle();
		if (!Pose)
		{
			return false;
		}

		const TBoundValueMap<AttributeType>* BoundValues = Pose->GetBoundValueMaps().Find<AttributeType>(FAttributeMappingKey::MakeFromTo<AttributeType>());
		if (!BoundValues)
		{
			return false;
		}

		// Binding indices are only comparable within the schema they were baked into.
		const FTypedSetSchema& AttributeTypedSet = BoundValues->GetTypedSet();
		if (AttributeTypedSet.GetAttributeSchema() != ActiveAttribute.TypedSet->GetAttributeSchema())
		{
			return false;
		}

		const FAttributeSetIndex SetIndex = AttributeTypedSet.GetIndex(BindingIndex);
		if (!SetIndex.IsValid())
		{
			return false;
		}

		OutValue = BoundValues->GetValue(SetIndex).Value;
		return true;
	}

	// Resolves an abstract skeleton bone label to its concrete bone identity in the rig hierarchy.
	// Returns an invalid key if the label does not resolve within the active set, or names a bone the hierarchy does not contain.
	static FRigElementKey ResolveBoneLabelKey(const FControlRigExecuteContext& ExecuteContext, const FUAFLabelBinding& LabelReferenceBinding, const URigHierarchy* Hierarchy)
	{
		if (Hierarchy == nullptr)
		{
			return FRigElementKey();
		}

		const FActiveSetAttribute ActiveAttribute = ResolveActiveSetAttribute(ExecuteContext, LabelReferenceBinding);
		if (!ActiveAttribute.IsValid())
		{
			return FRigElementKey();
		}

		const FRigElementKey BoneKey(ActiveAttribute.Name, ERigElementType::Bone);
		if (Hierarchy->GetIndex(BoneKey) == INDEX_NONE)
		{
			return FRigElementKey();
		}

		return BoneKey;
	}
}

FRigUnit_ResolveUAFLabel_Float_Execute()
{
	Value = 0.0f;
	Found = UE::UAF::ControlRig::Private::FindLabelAttributeValue(ExecuteContext, Label, Value);
}

FRigUnit_ResolveUAFLabel_Integer_Execute()
{
	Value = 0;
	Found = UE::UAF::ControlRig::Private::FindLabelAttributeValue(ExecuteContext, Label, Value);
}

FRigUnit_ResolveUAFLabel_Vector_Execute()
{
	Value = FVector::ZeroVector;
	Found = UE::UAF::ControlRig::Private::FindLabelAttributeValue(ExecuteContext, Label, Value);
}

FRigUnit_ResolveUAFLabel_Quaternion_Execute()
{
	Value = FQuat::Identity;
	Found = UE::UAF::ControlRig::Private::FindLabelAttributeValue(ExecuteContext, Label, Value);
}

FRigUnit_ResolveUAFLabel_Transform_Execute()
{
	Value = FTransform::Identity;
	Found = UE::UAF::ControlRig::Private::FindLabelAttributeValue(ExecuteContext, Label, Value);
}

FRigUnit_ResolveUAFLabel_BoneTransform_Execute()
{
	Found = false;
	Value = FTransform::Identity;

	const URigHierarchy* Hierarchy = ExecuteContext.Hierarchy;
	const FRigElementKey BoneKey = UE::UAF::ControlRig::Private::ResolveBoneLabelKey(ExecuteContext, Label, Hierarchy);
	if (!BoneKey.IsValid())
	{
		return;
	}

	Value = Hierarchy->GetGlobalTransform(BoneKey);
	Found = true;
}

FRigUnit_ResolveUAFLabel_BoneKey_Execute()
{
	Value = UE::UAF::ControlRig::Private::ResolveBoneLabelKey(ExecuteContext, Label, ExecuteContext.Hierarchy);
	Found = Value.IsValid();
}
