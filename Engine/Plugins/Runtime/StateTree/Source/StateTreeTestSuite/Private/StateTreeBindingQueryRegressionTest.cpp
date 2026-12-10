// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeTestTypes.h"

#include "Conditions/StateTreeCommonConditions.h"
#include "ISinglePropertyView.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "PropertyBindingBindingCollectionOwner.h"
#include "PropertyBindingDataView.h"
#include "PropertyBindingExtension.h"
#include "PropertyBindingPath.h"
#include "StateTreeAnyEnum.h"
#include "StateTreeBindingQuery.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorResult.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "UObject/UnrealType.h"

namespace UE::StateTree::Tests
{

struct FStateTreeTest_BindingQuery_BindingExtensionDispatch : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		struct FLegacyBindingExtension : FPropertyBindingExtension
		{
			bool bCanBind = false;

			virtual bool CanBindToProperty(const FPropertyBindingPath& InTargetPath, const IPropertyHandle& InPropertyHandle) const override
			{
				return bCanBind;
			}
		};
PRAGMA_ENABLE_DEPRECATION_WARNINGS

		struct FOwnerAwareBindingExtension : FLegacyBindingExtension
		{
			using FLegacyBindingExtension::CanBindToProperty;

			const IPropertyBindingBindingCollectionOwner* ExpectedOwner = nullptr;

			virtual bool CanBindToProperty(const IPropertyBindingBindingCollectionOwner& InBindingsOwner, const FPropertyBindingPath& InTargetPath, const IPropertyHandle& InPropertyHandle) const override
			{
				return &InBindingsOwner == ExpectedOwner;
			}
		};

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		UStateTreeTest_PropertyObjectInstanced* PropertyObject = NewObject<UStateTreeTest_PropertyObjectInstanced>(&Root);
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedPtr<ISinglePropertyView> PropertyView = PropertyEditor.CreateSingleProperty(PropertyObject, FName("A"), FSinglePropertyParams());
		AITEST_TRUE(TEXT("The property view is available"), PropertyView.IsValid());
		const TSharedPtr<IPropertyHandle> PropertyHandle = PropertyView->GetPropertyHandle();
		AITEST_TRUE(TEXT("The property handle is valid"), PropertyHandle.IsValid() && PropertyHandle->IsValidHandle());
		PropertyHandle->SetInstanceMetaData(UE::PropertyBinding::MetaDataStructIDName, Root.Parameters.ID.ToString());

		FLegacyBindingExtension LegacyExtension;
		AITEST_FALSE(TEXT("Legacy overrides retain their binding restrictions"),
			LegacyExtension.IsPropertyExtendable(PropertyObject->GetClass(), *PropertyHandle));
		LegacyExtension.bCanBind = true;
		AITEST_TRUE(TEXT("Legacy overrides can allow the same property"),
			LegacyExtension.IsPropertyExtendable(PropertyObject->GetClass(), *PropertyHandle));

		FOwnerAwareBindingExtension OwnerAwareExtension;
		OwnerAwareExtension.ExpectedOwner = &EditorData;
		AITEST_TRUE(TEXT("The new override receives the resolved owner and supersedes the legacy refusal"),
			OwnerAwareExtension.IsPropertyExtendable(PropertyObject->GetClass(), *PropertyHandle));
		OwnerAwareExtension.ExpectedOwner = nullptr;
		AITEST_FALSE(TEXT("The new override controls binding eligibility"),
			OwnerAwareExtension.IsPropertyExtendable(PropertyObject->GetClass(), *PropertyHandle));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_BindingExtensionDispatch, "System.StateTree.BindingQuery.BindingExtensionDispatch");

struct FStateTreeTest_BindingQuery_AnyEnum : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FProperty* Enum = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("EnterStateRunStatus"));
		const FProperty* Int = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("Value"));
		const FProperty* AnyEnum = FStateTreeCompareEnumConditionInstanceData::StaticStruct()->FindPropertyByName(FName("Left"));
		const FProperty* TypedEnum = FStateTreeCompareEnumConditionInstanceData::StaticStruct()->FindPropertyByName(FName("Right"));
		AITEST_NOT_NULL(TEXT("Enum property exists"), Enum);
		AITEST_NOT_NULL(TEXT("Int property exists"), Int);
		AITEST_NOT_NULL(TEXT("AnyEnum property exists"), AnyEnum);
		AITEST_NOT_NULL(TEXT("Typed enum property exists"), TypedEnum);

		using UE::PropertyBinding::EPropertyCompatibility;
		FStateTreeAnyEnum Value;
		AITEST_TRUE(TEXT("AllowAnyBinding accepts an enum source"),
			Editor::Bindings::ArePropertiesCompatible(*Enum, *AnyEnum, nullptr, &Value).Compatibility == EPropertyCompatibility::Compatible);
		AITEST_TRUE(TEXT("AllowAnyBinding does not accept a non-enum source"),
			Editor::Bindings::ArePropertiesCompatible(*Int, *AnyEnum, nullptr, &Value).Compatibility == EPropertyCompatibility::Incompatible);
		AITEST_TRUE(TEXT("Missing target data does not allow an arbitrary source"),
			Editor::Bindings::ArePropertiesCompatible(*Int, *AnyEnum, nullptr, nullptr).Compatibility == EPropertyCompatibility::Incompatible);
		AITEST_TRUE(TEXT("Value-dependent compatibility requires target data"),
			Editor::Bindings::ArePropertiesCompatible(*Enum, *AnyEnum, nullptr, nullptr).Compatibility == EPropertyCompatibility::Incompatible);
		AITEST_TRUE(TEXT("A typed target rejects a different enum"),
			Editor::Bindings::ArePropertiesCompatible(*Enum, *TypedEnum, nullptr, &Value).Compatibility == EPropertyCompatibility::Incompatible);
		Value.Enum = StaticEnum<EStateTreeRunStatus>();
		AITEST_TRUE(TEXT("A typed target accepts its matching enum"),
			Editor::Bindings::ArePropertiesCompatible(*Enum, *TypedEnum, nullptr, &Value).Compatibility == EPropertyCompatibility::Compatible);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_AnyEnum, "System.StateTree.BindingQuery.AnyEnum");

struct FStateTreeTest_BindingQuery_References : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using UE::PropertyBinding::EPropertyCompatibility;
		const UStruct* StructRefData = FTestTask_PrintValue_StructRef_NoBindingUpdateInstanceData::StaticStruct();
		const FProperty* Struct = StructRefData->FindPropertyByName(FName("PropertyStruct"));
		const FProperty* StructRef = StructRefData->FindPropertyByName(FName("StructRef"));
		const FProperty* Int = StructRefData->FindPropertyByName(FName("Value"));
		AITEST_NOT_NULL(TEXT("Struct property exists"), Struct);
		AITEST_NOT_NULL(TEXT("StructRef property exists"), StructRef);
		AITEST_NOT_NULL(TEXT("Int property exists"), Int);
		AITEST_TRUE(TEXT("StructRef accepts its declared base struct"),
			Editor::Bindings::ArePropertiesCompatible(*Struct, *StructRef, nullptr, nullptr).Compatibility == EPropertyCompatibility::Compatible);
		AITEST_TRUE(TEXT("StructRef accepts a reference to the same base struct"),
			Editor::Bindings::ArePropertiesCompatible(*StructRef, *StructRef, nullptr, nullptr).Compatibility == EPropertyCompatibility::Compatible);
		AITEST_TRUE(TEXT("StructRef rejects a scalar"),
			Editor::Bindings::ArePropertiesCompatible(*Int, *StructRef, nullptr, nullptr).Compatibility == EPropertyCompatibility::Incompatible);

		const FProperty* Ref = FStateTreeTest_PropertyRefTargetStruct::StaticStruct()->FindPropertyByName(FName("RefToStruct"));
		AITEST_NOT_NULL(TEXT("PropertyRef property exists"), Ref);
		FStateTreeTest_PropertyRefTargetStruct Target;
		FStateTreeTest_PropertyStruct Source;
		AITEST_TRUE(TEXT("PropertyRef accepts its declared struct"),
			Editor::Bindings::ArePropertiesCompatible(*Struct, *Ref, &Source, &Target.RefToStruct).Compatibility == EPropertyCompatibility::Compatible);
		AITEST_TRUE(TEXT("PropertyRef rejects a different type"),
			Editor::Bindings::ArePropertiesCompatible(*Int, *Ref, nullptr, &Target.RefToStruct).Compatibility == EPropertyCompatibility::Incompatible);
		AITEST_TRUE(TEXT("PropertyRef requires its target value"),
			Editor::Bindings::ArePropertiesCompatible(*Struct, *Ref, &Source, nullptr).Compatibility == EPropertyCompatibility::Incompatible);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_References, "System.StateTree.BindingQuery.References");

struct FStateTreeTest_BindingQuery_DelegatesAndOutputDirection : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		using UE::PropertyBinding::EPropertyCompatibility;
		const FProperty* Dispatcher = FTestTask_BroadcastDelegate_InstanceData::StaticStruct()->FindPropertyByName(FName("OnEnterDelegate"));
		const FProperty* Listener = FTestTask_ListenDelegate_InstanceData::StaticStruct()->FindPropertyByName(FName("Listener"));
		const FProperty* Int = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("Value"));
		const FProperty* Enum = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("EnterStateRunStatus"));
		AITEST_NOT_NULL(TEXT("Dispatcher exists"), Dispatcher);
		AITEST_NOT_NULL(TEXT("Listener exists"), Listener);
		AITEST_NOT_NULL(TEXT("Int property exists"), Int);
		AITEST_NOT_NULL(TEXT("Enum property exists"), Enum);
		AITEST_TRUE(TEXT("A dispatcher binds to a listener"),
			Editor::Bindings::ArePropertiesCompatible(*Dispatcher, *Listener, nullptr, nullptr).Compatibility == EPropertyCompatibility::Compatible);
		AITEST_TRUE(TEXT("A scalar cannot bind to a listener"),
			Editor::Bindings::ArePropertiesCompatible(*Int, *Listener, nullptr, nullptr).Compatibility == EPropertyCompatibility::Incompatible);
		AITEST_TRUE(TEXT("Delegates cannot be output bindings"),
			Editor::Bindings::AreOutputPropertiesCompatible(*Dispatcher, *Listener).Compatibility == EPropertyCompatibility::Incompatible);
		AITEST_TRUE(TEXT("Enum outputs promote into integer destinations"),
			Editor::Bindings::AreOutputPropertiesCompatible(*Enum, *Int).Compatibility == EPropertyCompatibility::Promotable);
		AITEST_TRUE(TEXT("Integer outputs cannot be copied into enum destinations"),
			Editor::Bindings::AreOutputPropertiesCompatible(*Int, *Enum).Compatibility == EPropertyCompatibility::Incompatible);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_DelegatesAndOutputDirection, "System.StateTree.BindingQuery.DelegatesAndOutputDirection");

struct FStateTreeTest_BindingQuery_CompatibilityDiagnostics : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FProperty* Int = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("Value"));
		const FProperty* Enum = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("EnterStateRunStatus"));
		const FProperty* Array = FTestTask_PrintValueInstanceData::StaticStruct()->FindPropertyByName(FName("ArrayValue"));
		const FProperty* TypedEnum = FStateTreeCompareEnumConditionInstanceData::StaticStruct()->FindPropertyByName(FName("Right"));
		const FProperty* StructRef = FTestTask_PrintValue_StructRef_NoBindingUpdateInstanceData::StaticStruct()->FindPropertyByName(FName("StructRef"));
		const FProperty* UnspecifiedRef = FStateTreeTest_StructRefWithoutBase::StaticStruct()->FindPropertyByName(FName("StructRef"));
		const FProperty* OtherStruct = FTestTask_OutputBindingsTaskInstanceData::StaticStruct()->FindPropertyByName(FName("OutputIntWrapper"));
		const FProperty* Ref = FStateTreeTest_PropertyRefTargetStruct::StaticStruct()->FindPropertyByName(FName("RefToStruct"));
		const FProperty* Dispatcher = FTestTask_BroadcastDelegate_InstanceData::StaticStruct()->FindPropertyByName(FName("OnEnterDelegate"));
		const FProperty* Listener = FTestTask_ListenDelegate_InstanceData::StaticStruct()->FindPropertyByName(FName("Listener"));
		AITEST_NOT_NULL(TEXT("Int property exists"), Int);
		AITEST_NOT_NULL(TEXT("Enum property exists"), Enum);
		AITEST_NOT_NULL(TEXT("Array property exists"), Array);
		AITEST_NOT_NULL(TEXT("Typed enum property exists"), TypedEnum);
		AITEST_NOT_NULL(TEXT("StructRef property exists"), StructRef);
		AITEST_NOT_NULL(TEXT("The reference without base metadata exists"), UnspecifiedRef);
		AITEST_NOT_NULL(TEXT("Other struct property exists"), OtherStruct);
		AITEST_NOT_NULL(TEXT("PropertyRef property exists"), Ref);
		AITEST_NOT_NULL(TEXT("Dispatcher exists"), Dispatcher);
		AITEST_NOT_NULL(TEXT("Listener exists"), Listener);

		FStateTreeAnyEnum EnumValue;
		FStateTreeTest_PropertyRefTargetStruct RefValue;
		const FStateTreeBindingCompatibilityResult Rejections[] =
		{
			Editor::Bindings::ArePropertiesCompatible(*Enum, *TypedEnum, nullptr, nullptr),
			Editor::Bindings::ArePropertiesCompatible(*Enum, *TypedEnum, nullptr, &EnumValue),
			Editor::Bindings::ArePropertiesCompatible(*OtherStruct, *StructRef, nullptr, nullptr),
			Editor::Bindings::ArePropertiesCompatible(*OtherStruct, *UnspecifiedRef, nullptr, nullptr),
			Editor::Bindings::ArePropertiesCompatible(*UnspecifiedRef, *StructRef, nullptr, nullptr),
			Editor::Bindings::ArePropertiesCompatible(*Int, *Ref, nullptr, nullptr),
			Editor::Bindings::ArePropertiesCompatible(*Int, *Ref, nullptr, &RefValue.RefToStruct),
			Editor::Bindings::ArePropertiesCompatible(*Int, *Listener, nullptr, nullptr),
			Editor::Bindings::ArePropertiesCompatible(*Int, *Array, nullptr, nullptr),
			Editor::Bindings::AreOutputPropertiesCompatible(*Dispatcher, *Int),
			Editor::Bindings::AreOutputPropertiesCompatible(*Int, *Listener),
			Editor::Bindings::AreOutputPropertiesCompatible(*Int, *Array),
		};
		const EPropertyCompatibility FastRejections[] =
		{
			Editor::Bindings::GetPropertyCompatibility(*Enum, *TypedEnum, nullptr, nullptr),
			Editor::Bindings::GetPropertyCompatibility(*Enum, *TypedEnum, nullptr, &EnumValue),
			Editor::Bindings::GetPropertyCompatibility(*OtherStruct, *StructRef, nullptr, nullptr),
			Editor::Bindings::GetPropertyCompatibility(*OtherStruct, *UnspecifiedRef, nullptr, nullptr),
			Editor::Bindings::GetPropertyCompatibility(*UnspecifiedRef, *StructRef, nullptr, nullptr),
			Editor::Bindings::GetPropertyCompatibility(*Int, *Ref, nullptr, nullptr),
			Editor::Bindings::GetPropertyCompatibility(*Int, *Ref, nullptr, &RefValue.RefToStruct),
			Editor::Bindings::GetPropertyCompatibility(*Int, *Listener, nullptr, nullptr),
			Editor::Bindings::GetPropertyCompatibility(*Int, *Array, nullptr, nullptr),
			Editor::Bindings::GetOutputPropertyCompatibility(*Dispatcher, *Int),
			Editor::Bindings::GetOutputPropertyCompatibility(*Int, *Listener),
			Editor::Bindings::GetOutputPropertyCompatibility(*Int, *Array),
		};
		static_assert(UE_ARRAY_COUNT(FastRejections) == UE_ARRAY_COUNT(Rejections));
		for (int32 RejectionIndex = 0; RejectionIndex < UE_ARRAY_COUNT(Rejections); ++RejectionIndex)
		{
			const FStateTreeBindingCompatibilityResult& Result = Rejections[RejectionIndex];
			AITEST_TRUE(TEXT("Candidate filtering and diagnostics agree on every refusal"), FastRejections[RejectionIndex] == Result.Compatibility);
			AITEST_TRUE(TEXT("Rejections retain their incompatible grade"), Result.Compatibility == EPropertyCompatibility::Incompatible);
			AITEST_FALSE(TEXT("The convenience query agrees with the grade"), Result.IsCompatible());
			AITEST_TRUE(TEXT("Every rejected case explains why"), Result.Messages.Num() > 0);
			AITEST_TRUE(TEXT("A rejection carries an error"), Result.Messages[0].Severity == EMessageSeverity::Error);
			AITEST_FALSE(TEXT("The rejection explanation is not empty"), Result.Messages[0].Message.IsEmpty());
			AITEST_FALSE(TEXT("Compatibility diagnostics use the shared formatter"), Result.ToString().IsEmpty());
		}

		AITEST_FALSE(TEXT("Missing data and an enum mismatch have distinct explanations"),
			Rejections[0].Messages[0].Message.EqualTo(Rejections[1].Messages[0].Message));
		AITEST_TRUE(TEXT("The missing-value diagnostic identifies the target"),
			Rejections[0].Messages[0].Message.ToString().Contains(TypedEnum->GetDisplayNameText().ToString()));

		const FStateTreeBindingCompatibilityResult Accepted[] =
		{
			Editor::Bindings::ArePropertiesCompatible(*Int, *Int, nullptr, nullptr),
			Editor::Bindings::AreOutputPropertiesCompatible(*Enum, *Int),
			Editor::Bindings::ArePropertiesCompatible(*TypedEnum, *TypedEnum, &EnumValue, &EnumValue),
		};
		const EPropertyCompatibility FastAccepted[] =
		{
			Editor::Bindings::GetPropertyCompatibility(*Int, *Int, nullptr, nullptr),
			Editor::Bindings::GetOutputPropertyCompatibility(*Enum, *Int),
			Editor::Bindings::GetPropertyCompatibility(*TypedEnum, *TypedEnum, &EnumValue, &EnumValue),
		};
		static_assert(UE_ARRAY_COUNT(FastAccepted) == UE_ARRAY_COUNT(Accepted));
		for (int32 AcceptedIndex = 0; AcceptedIndex < UE_ARRAY_COUNT(Accepted); ++AcceptedIndex)
		{
			const FStateTreeBindingCompatibilityResult& Result = Accepted[AcceptedIndex];
			AITEST_TRUE(TEXT("Candidate filtering retains the exact match or promotion grade"), FastAccepted[AcceptedIndex] == Result.Compatibility);
			AITEST_TRUE(TEXT("Exact matches and promotions remain bindable"), Result.IsCompatible());
			AITEST_TRUE(TEXT("Accepted bindings need no refusal diagnostics"), Result.Messages.IsEmpty());
		}

		AITEST_TRUE(TEXT("Promotion is not collapsed into exact compatibility"), Accepted[1].Compatibility == EPropertyCompatibility::Promotable);
		AITEST_TRUE(TEXT("AnyEnum struct copies preserve the generic compatibility fall-through"),
			Accepted[2].Compatibility == EPropertyCompatibility::Compatible);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_CompatibilityDiagnostics, "System.StateTree.BindingQuery.CompatibilityDiagnostics");

// Direct compatibility calls cannot catch the panel adding a property offset to a null container.
struct FStateTreeTest_BindingQuery_CachedBindingNullTarget : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		struct FObservedCompatibility
		{
			bool bEvaluated = false;
			int32 ExplanationCount = 0;
			const void* TargetValue = nullptr;
			FStateTreeBindingCompatibilityResult Result;
		};

		struct FCachedBindingData : UE::PropertyBinding::FCachedBindingData
		{
			using UE::PropertyBinding::FCachedBindingData::FCachedBindingData;
			FObservedCompatibility* Observed = nullptr;

			virtual bool DeterminePropertiesCompatibilityInternal(
				const FProperty* InSourceProperty,
				const FProperty* InTargetProperty,
				const void* InSourcePropertyValue,
				const void* InTargetPropertyValue,
				bool& bOutAreCompatible) const override
			{
				Observed->bEvaluated = true;
				Observed->TargetValue = InTargetPropertyValue;
				if (InTargetPropertyValue != nullptr)
				{
					bOutAreCompatible = false;
					return true;
				}

				bOutAreCompatible = Editor::Bindings::GetPropertyCompatibility(*InSourceProperty, *InTargetProperty, InSourcePropertyValue, InTargetPropertyValue) != EPropertyCompatibility::Incompatible;
				return true;
			}

			virtual FText ExplainIncompatibility(
				const FProperty* InSourceProperty,
				const FProperty* InTargetProperty,
				const void* InSourcePropertyValue,
				const void* InTargetPropertyValue) const override
			{
				++Observed->ExplanationCount;
				if (InTargetPropertyValue != nullptr)
				{
					return FText::GetEmpty();
				}

				Observed->Result = Editor::Bindings::ArePropertiesCompatible(*InSourceProperty, *InTargetProperty, InSourcePropertyValue, InTargetPropertyValue);
				return Observed->Result.Messages.IsEmpty() ? FText::GetEmpty() : Observed->Result.Messages[0].Message;
			}
		};

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		Root.Parameters.Parameters.AddProperty(FName("Target"), EPropertyBagPropertyType::Object, UStateTreeTest_PropertyObjectInstanced::StaticClass());
		FPropertyBindingPath TargetPath(Root.Parameters.ID, FName("Target"));
		TargetPath.AddPathSegment(FName("EnumValue"));
		EditorData.AddPropertyBinding(FPropertyBindingPath(SourceID, FName("EnterStateRunStatus")), TargetPath);

		// Keep a leaf handle alive while the bound object's value is unavailable.
		UStateTreeTest_PropertyObjectInstanced* PropertyObject = NewObject<UStateTreeTest_PropertyObjectInstanced>();
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedPtr<ISinglePropertyView> PropertyView = PropertyEditor.CreateSingleProperty(PropertyObject, FName("EnumValue"), FSinglePropertyParams());
		AITEST_TRUE(TEXT("The leaf property view is available"), PropertyView.IsValid());
		const TSharedPtr<IPropertyHandle> PropertyHandle = PropertyView->GetPropertyHandle();
		AITEST_TRUE(TEXT("The leaf handle is valid"), PropertyHandle.IsValid() && PropertyHandle->IsValidHandle());

		FObservedCompatibility Observed;
		FCachedBindingData CachedData(&EditorData, TargetPath, PropertyHandle, {});
		CachedData.Observed = &Observed;
		CachedData.UpdateData();
		AITEST_TRUE(TEXT("The cached panel binding reaches compatibility evaluation"), Observed.bEvaluated);
		AITEST_EQUAL(TEXT("Only the existing binding gets an explanation"), Observed.ExplanationCount, 1);
		AITEST_NULL(TEXT("A null container is passed as a null property value"), Observed.TargetValue);
		AITEST_FALSE(TEXT("An unavailable AnyEnum value cannot be bound"), Observed.Result.IsCompatible());
		AITEST_EQUAL(TEXT("An unavailable value produces one diagnostic"), Observed.Result.Messages.Num(), 1);
		const FText ExpectedMessage = FText::Format(
			NSLOCTEXT("StateTreeEditor", "BindingEnumValueUnavailable", "Cannot check '{0}' because its enum value is unavailable."),
			PropertyHandle->GetProperty()->GetDisplayNameText());
		AITEST_TRUE(TEXT("The refusal identifies the unavailable enum value"), Observed.Result.Messages[0].Message.EqualTo(ExpectedMessage));
		AITEST_TRUE(TEXT("The selected binding tooltip includes the specific refusal"), CachedData.GetTooltipText().ToString().Contains(ExpectedMessage.ToString()));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_CachedBindingNullTarget, "System.StateTree.BindingQuery.CachedBindingNullTarget");

struct FStateTreeTest_BindingQuery_CachedBindingTooltipLiteralText : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		struct FCachedBindingData : UE::PropertyBinding::FCachedBindingData
		{
			using UE::PropertyBinding::FCachedBindingData::FCachedBindingData;
			FText Diagnostic;

			virtual FText ExplainIncompatibility(
				const FProperty* InSourceProperty,
				const FProperty* InTargetProperty,
				const void* InSourcePropertyValue,
				const void* InTargetPropertyValue) const override
			{
				return Diagnostic;
			}
		};

		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		Root.Parameters.Parameters.AddProperty(FName("Target"), EPropertyBagPropertyType::Object, UStateTreeTest_PropertyObjectInstanced::StaticClass());
		FPropertyBindingPath TargetPath(Root.Parameters.ID, FName("Target"));
		TargetPath.AddPathSegment(FName("EnumValue"));
		EditorData.AddPropertyBinding(FPropertyBindingPath(SourceID, FName("EnterStateRunStatus")), TargetPath);

		UStateTreeTest_PropertyObjectInstanced* PropertyObject = NewObject<UStateTreeTest_PropertyObjectInstanced>();
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedPtr<ISinglePropertyView> PropertyView = PropertyEditor.CreateSingleProperty(PropertyObject, FName("EnumValue"), FSinglePropertyParams());
		AITEST_TRUE(TEXT("The leaf property view is available"), PropertyView.IsValid());
		const TSharedPtr<IPropertyHandle> PropertyHandle = PropertyView->GetPropertyHandle();
		AITEST_TRUE(TEXT("The leaf handle is valid"), PropertyHandle.IsValid() && PropertyHandle->IsValidHandle());

		FCachedBindingData CachedData(&EditorData, TargetPath, PropertyHandle, {});
		// Diagnostic text is data, even when it contains tooltip argument names or formatting escapes.
		const FString LiteralDiagnostic = TEXT("Cannot bind '{SourceStruct}' to '`{Mode`}' (``).");
		CachedData.Diagnostic = FText::AsCultureInvariant(LiteralDiagnostic);
		CachedData.UpdateData();
		const FString Tooltip = CachedData.GetTooltipText().ToString();
		AITEST_TRUE(FString::Printf(TEXT("The final tooltip preserves literal diagnostic text: %s"), *Tooltip), Tooltip.Contains(LiteralDiagnostic));

		EditorData.RemovePropertyBinding(TargetPath);
		CachedData.UpdateData();
		AITEST_FALSE(TEXT("An unbound property's tooltip drops the old diagnostic"), CachedData.GetTooltipText().ToString().Contains(LiteralDiagnostic));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_CachedBindingTooltipLiteralText, "System.StateTree.BindingQuery.CachedBindingTooltipLiteralText");

struct FStateTreeTest_BindingQuery_ReflectedCompatibilityResult : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const UScriptStruct* ResultStruct = FStateTreeBindingCompatibilityResult::StaticStruct();
		AITEST_NOT_NULL(TEXT("Compatibility messages are accessible through reflection"),
			FindFProperty<FArrayProperty>(ResultStruct, FName("Messages")));
		const FEnumProperty* Compatibility = FindFProperty<FEnumProperty>(ResultStruct, FName("Compatibility"));
		AITEST_NOT_NULL(TEXT("The compatibility grade is reflected"), Compatibility);
		AITEST_TRUE(TEXT("The existing compatibility enum is reused"), Compatibility->GetEnum() == StaticEnum<EPropertyCompatibility>());
		AITEST_NULL(TEXT("Compatibility has no independently stored success flag"),
			ResultStruct->FindPropertyByName(FName("bSuccess")));
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_ReflectedCompatibilityResult, "System.StateTree.BindingQuery.ReflectedCompatibilityResult");

struct FStateTreeTest_BindingQuery_NodeDefinition : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		AITEST_TRUE(TEXT("State-owned rows find the enclosing editor data's binding collection"),
			UE::PropertyBinding::FindBindingsOwner(&Root) == static_cast<IPropertyBindingBindingCollectionOwner*>(&EditorData));
		FGuid NodeID;
		FGuid InstanceID;
		{
			const FStateTreeEditorNode& Task = Root.AddTask<FTestTask_BroadcastDelegate>(FName("Broadcast"));
			NodeID = Task.GetNodeID();
			InstanceID = Task.ID;
		}

		const FStateTreeEditorResult Refusal = Editor::Bindings::CanBeBindingTarget(EditorData, FPropertyBindingPath(NodeID, FName("EnterStateResult")));
		AITEST_FALSE(TEXT("Scalar node definition fields cannot be bound"), Refusal.bSuccess);
		AITEST_EQUAL(TEXT("Node definition rejection produces one diagnostic"), Refusal.Messages.Num(), 1);
		AITEST_TRUE(TEXT("The refusal comes from the node restriction, not path resolution"), Refusal.Messages[0].Message.EqualTo(
			NSLOCTEXT("StateTreeEditor", "BindingTargetOnNodeStruct", "Node definition properties only support property reference and delegate listener bindings.")));
		AITEST_TRUE(TEXT("Instance data remains bindable"),
			Editor::Bindings::CanBeBindingTarget(EditorData, FPropertyBindingPath(InstanceID, FName("OnEnterDelegate"))).bSuccess);

		const FStateTreeEditorNode& RefTask = Root.AddTask<FTestTask_PropertyRefOnNodeAndInstance>(FName("Ref"));
		AITEST_TRUE(TEXT("Node property refs retain their exemption"),
			Editor::Bindings::CanBeBindingTarget(EditorData, FPropertyBindingPath(RefTask.GetNodeID(), FName("RefOnNode"))).bSuccess);
		const FStateTreeEditorNode& ListenerTask = Root.AddTask<FTestTask_ListenerOnNode>(FName("Listener"));
		AITEST_TRUE(TEXT("Node delegate listeners retain their exemption"),
			Editor::Bindings::CanBeBindingTarget(EditorData, FPropertyBindingPath(ListenerTask.GetNodeID(), FName("ListenerOnNode"))).bSuccess);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_NodeDefinition, "System.StateTree.BindingQuery.NodeDefinition");

struct FStateTreeTest_BindingQuery_NestedParameterInput : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		const FGuid SourceID = Root.AddTask<FTestTask_PrintValue>(FName("Source")).ID;
		const FGuid TargetID = Root.AddTask<FTestTask_NestedInputValidation>(FName("Target")).ID;
		AITEST_TRUE(TEXT("The source task is added"), SourceID.IsValid());
		AITEST_TRUE(TEXT("The target task is added"), TargetID.IsValid());
		FPropertyBindingPath TargetPath(TargetID);
		TargetPath.AddPathSegment(FName("NestedProperty"));
		AITEST_TRUE(TEXT("The Parameter struct holding the nested Input is bindable"),
			Editor::Bindings::CanBeBindingTarget(EditorData, TargetPath).bSuccess);
		TargetPath.AddPathSegment(FName("RequiredInput"));
		AITEST_TRUE(TEXT("A Parameter struct permits binding its required nested Input"),
			Editor::Bindings::CanBeBindingTarget(EditorData, TargetPath).bSuccess);

		EditorData.AddPropertyBinding(FPropertyBindingPath(SourceID, FName("Value")), TargetPath);
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		AITEST_TRUE(TEXT("The nested binding satisfies the compiler's required-input validation"), Compiler.Compile(&StateTree));

		const FGuid ConditionID = Root.AddEnterCondition<FStateTreeCompareEnumCondition>().ID;
		FPropertyBindingPath InputPath(ConditionID, FName("Left"));
		AITEST_TRUE(TEXT("A top-level Input remains bindable"),
			Editor::Bindings::CanBeBindingTarget(EditorData, InputPath).bSuccess);
		InputPath.AddPathSegment(FName("Value"));
		AITEST_FALSE(TEXT("A Parameter child does not bypass its parent's Input usage"),
			Editor::Bindings::CanBeBindingTarget(EditorData, InputPath).bSuccess);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_NestedParameterInput, "System.StateTree.BindingQuery.NestedParameterInput");

struct FStateTreeTest_BindingQuery_NullObjectPathRemainsBindable : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		struct FOwner : IPropertyBindingBindingCollectionOwner
		{
			FPropertyBindingDataView DataView;
			virtual void GetBindableStructs(FGuid, TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>>&) const override
			{
			}

			virtual bool GetBindableStructByID(FGuid, TInstancedStruct<FPropertyBindingBindableStructDescriptor>&) const override
			{
				return false;
			}

			virtual bool GetBindingDataViewByID(FGuid, FPropertyBindingDataView& OutDataView) const override
			{
				OutDataView = DataView;
				return true;
			}

			virtual FPropertyBindingBindingCollection* GetEditorPropertyBindings() override
			{
				return nullptr;
			}

			virtual const FPropertyBindingBindingCollection* GetEditorPropertyBindings() const override
			{
				return nullptr;
			}

			virtual void CreateParametersForStruct(FGuid, TArrayView<UE::PropertyBinding::FPropertyCreationDescriptor>) override
			{
			}
		};

		UStateTreeTest_PropertyObject* Object = NewObject<UStateTreeTest_PropertyObject>();
		AITEST_NULL(TEXT("The nested object starts null"), Object->InstancedObject.Get());
		FOwner Owner;
		Owner.DataView = FPropertyBindingDataView(Object);
		FPropertyBindingPath Path(FGuid::NewGuid());
		Path.AddPathSegment(FName("InstancedObject"));
		Path.AddPathSegment(FName("InstancedStruct"));
		const FStateTreeEditorResult Result = Editor::Bindings::CanBeBindingTarget(Owner, Path);
		AITEST_TRUE(TEXT("An otherwise legal path remains bindable when an intermediate object is null"), Result.bSuccess);
		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_BindingQuery_NullObjectPathRemainsBindable, "System.StateTree.BindingQuery.NullObjectPathRemainsBindable");

}
