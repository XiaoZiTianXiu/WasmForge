// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFOutputCustomizationTestData.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextTest.h"
#include "BindableValue/UAFBindableOutputCustomization.h"
#include "CQTest.h"
#include "Editor.h"
#include "Entries/AnimNextVariableEntry.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Modules/ModuleManager.h"
#include "NativeInputVariableTestTypes.h"
#include "ObjectTools.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "RigVMModel/RigVMClient.h"
#include "UAFTestsUtilities.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/VariablePickerArgs.h"

namespace UE::UAF::Tests
{

struct FOutputCustomizationTestAccess
{
	static Editor::FVariablePickerArgs MakePicker(Editor::FBindableOutputCustomization& InCustomization)
	{
		return InCustomization.MakePickerArgs();
	}

	static bool HasMultipleValues(const Editor::FBindableOutputCustomization& InCustomization)
	{
		return InCustomization.bMultipleValues;
	}

	static UncookedOnly::EBindingValidationResult GetValidation(const Editor::FBindableOutputCustomization& InCustomization)
	{
		return InCustomization.CachedValidationResult;
	}

	static FText GetDisplayName(const Editor::FBindableOutputCustomization& InCustomization)
	{
		return InCustomization.GetBindingDisplayName();
	}

	static const UObject* GetDeclaredTypeObject(const Editor::FBindableOutputCustomization& InCustomization)
	{
		return InCustomization.DeclaredTypeObject.Get();
	}

	static bool IsContainerElement(const Editor::FBindableOutputCustomization& InCustomization)
	{
		return InCustomization.Handle->GetProperty()->GetOwner<FProperty>() != nullptr;
	}
};

TEST_CLASS(FUAFOutputCustomizationTests, "Animation.UAF.Editor")
{
	UUAFSystem* System = nullptr;
	UUAFSharedVariables* Provider = nullptr;
	TArray<UUAFOutputCustomizationTestObject*> Objects;
	TSharedPtr<IPropertyRowGenerator> Rows;
	TSharedPtr<Editor::FBindableOutputCustomization> Customization;
	TSharedPtr<Editor::FBindableOutputCustomization> StructCustomization;
	TArray<TSharedPtr<Editor::FBindableOutputCustomization>> EnumCustomizations;

	BEFORE_EACH()
	{
		System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("OutputCustomizationSystem")));
		Provider = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("OutputCustomizationProvider")));
		for (EUAFVariableScope Scope : { EUAFVariableScope::Input, EUAFVariableScope::Output, EUAFVariableScope::Local })
		{
			const FName Name = Scope == EUAFVariableScope::Input ? FName("Input") : Scope == EUAFVariableScope::Output ? FName("Output") : FName("Local");
			IUAFRigVMVariableInterface* Entry = UAFTestsUtilities::AddVariable(Provider, FAnimNextParamType::GetType<float>(), Name.ToString(), TEXT("1.0"));
			Entry->SetVariableScope(Scope);
		}
		IUAFRigVMVariableInterface* Position = UAFTestsUtilities::AddVariable(Provider, FAnimNextParamType::GetType<FVector>(), TEXT("Position"), TEXT("(X=1,Y=2,Z=3)"));
		Position->SetVariableScope(EUAFVariableScope::Output);
		FPropertyEditorModule& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		Rows = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
		Rows->RegisterInstancedCustomPropertyTypeLayout(FBindableOutputFloat::StaticStruct()->GetFName(),
			FOnGetPropertyTypeCustomizationInstance::CreateLambda([this]()
			{
				Customization = MakeShared<Editor::FBindableOutputCustomization>();
				return Customization.ToSharedRef();
			}));
		Rows->RegisterInstancedCustomPropertyTypeLayout(FBindableOutputStruct::StaticStruct()->GetFName(),
			FOnGetPropertyTypeCustomizationInstance::CreateLambda([this]()
			{
				StructCustomization = MakeShared<Editor::FBindableOutputCustomization>();
				return StructCustomization.ToSharedRef();
			}));
		Rows->RegisterInstancedCustomPropertyTypeLayout(FBindableOutputEnum::StaticStruct()->GetFName(),
			FOnGetPropertyTypeCustomizationInstance::CreateLambda([this]()
			{
				return EnumCustomizations.Add_GetRef(MakeShared<Editor::FBindableOutputCustomization>()).ToSharedRef();
			}));
	}

	AFTER_EACH()
	{
		Customization.Reset();
		StructCustomization.Reset();
		EnumCustomizations.Reset();
		Rows.Reset();
		for (UUAFOutputCustomizationTestObject* Object : Objects)
		{
			Object->RemoveFromRoot();
		}
		Objects.Reset();
		ObjectTools::DeleteSingleObject(System);
		ObjectTools::DeleteSingleObject(Provider);
		FUtils::CleanupAfterTests();
	}

	UUAFOutputCustomizationTestObject* AddObject()
	{
		UUAFOutputCustomizationTestObject* Object = NewObject<UUAFOutputCustomizationTestObject>(System, NAME_None, RF_Transactional);
		Object->AddToRoot();
		Objects.Add(Object);
		return Object;
	}

	void GenerateRows()
	{
		TArray<UObject*> Selected;
		for (UUAFOutputCustomizationTestObject* Object : Objects)
		{
			Selected.Add(Object);
		}
		Rows->SetObjects(Selected);
	}

	FAnimNextSoftVariableReference Ref(FName InName) const
	{
		return FAnimNextSoftVariableReference::FromName(InName, FSoftObjectPath(Provider));
	}

	static FAnimNextSoftVariableReference StructRef(FName InName, const UScriptStruct* InStruct)
	{
		return FAnimNextSoftVariableReference::FromName(InName, FSoftObjectPath(InStruct));
	}

	TEST_METHOD(Picker_FiltersContextScopeAndWholeVariableType)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFOutputCustomizationTestObject* Object = AddObject();
			GenerateRows();
			ASSERT_THAT(IsNotNull(Customization.Get()));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*Customization);

			// Scope filtering runs on registry export flags, never on a per-variable load
			auto GetFlags = [&Args](EAnimNextExportedVariableFlags& OutInclude, EAnimNextExportedVariableFlags& OutExclude)
			{
				OutInclude = Args.FlagInclusionFilter;
				OutExclude = Args.FlagExclusionFilter;
				Args.OnGetIncludeExcludeFilter.ExecuteIfBound(OutInclude, OutExclude);
			};
			EAnimNextExportedVariableFlags Include = EAnimNextExportedVariableFlags::NoFlags;
			EAnimNextExportedVariableFlags Exclude = EAnimNextExportedVariableFlags::NoFlags;
			GetFlags(Include, Exclude);
			ASSERT_THAT(IsTrue(EnumHasAllFlags(Include, EAnimNextExportedVariableFlags::Declared)));
			ASSERT_THAT(IsTrue(EnumHasAllFlags(Exclude, EAnimNextExportedVariableFlags::Input | EAnimNextExportedVariableFlags::Referenced)));
			Args.OnContextSensitivityChanged.ExecuteIfBound(false);
			GetFlags(Include, Exclude);
			ASSERT_THAT(IsTrue(EnumHasAllFlags(Include, EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public)));
			ASSERT_THAT(IsTrue(EnumHasAllFlags(Exclude, EAnimNextExportedVariableFlags::Input | EAnimNextExportedVariableFlags::Referenced)));

			// The pick itself still rejects Input destinations and incompatible types
			Args.OnVariablePicked.Execute(Ref("Input"), FAnimNextParamType::GetType<float>());
			ASSERT_THAT(IsFalse(Object->Output.HasBinding()));
			Args.OnVariablePicked.Execute(Ref("Position"), FAnimNextParamType::GetType<FVector>());
			ASSERT_THAT(IsFalse(Object->Output.HasBinding()));
			Args.OnVariablePicked.Execute(Ref("Output"), FAnimNextParamType::GetType<float>());
			ASSERT_THAT(IsTrue(Object->Output.HasBinding()));
			ASSERT_THAT(IsTrue(UncookedOnly::FUtils::HasSharedVariableDependency(System, Provider)));
			ASSERT_THAT(AreEqual(UncookedOnly::EBindingValidationResult::Valid, FOutputCustomizationTestAccess::GetValidation(*Customization)));
		});
	}

	TEST_METHOD(Picker_DependencyAndBindingUndoTogether)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFOutputCustomizationTestObject* Object = AddObject();
			GenerateRows();
			ASSERT_THAT(IsNotNull(Customization.Get()));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*Customization);
			Args.OnVariablePicked.Execute(Ref("Output"), FAnimNextParamType::GetType<float>());
			ASSERT_THAT(IsTrue(Object->Output.HasBinding()));
			ASSERT_THAT(IsTrue(UncookedOnly::FUtils::HasSharedVariableDependency(System, Provider)));
			GEditor->UndoTransaction();
			ASSERT_THAT(IsFalse(Object->Output.HasBinding()));
			ASSERT_THAT(IsFalse(UncookedOnly::FUtils::HasSharedVariableDependency(System, Provider)));
			GEditor->RedoTransaction();
			ASSERT_THAT(IsTrue(Object->Output.HasBinding()));
			ASSERT_THAT(IsTrue(UncookedOnly::FUtils::HasSharedVariableDependency(System, Provider)));
		});
	}

	TEST_METHOD(SubPropertyPicker_ResolvesMultipleSelection)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFOutputCustomizationTestObject* First = AddObject();
			UUAFOutputCustomizationTestObject* Second = AddObject();
			FUAFOutputPropertyBinding Binding;
			Binding.TargetVariable = FAnimNextVariableReference(Ref("Output"));
			First->Output.SetBinding(Binding);
			GenerateRows();
			ASSERT_THAT(IsNotNull(Customization.Get()));
			ASSERT_THAT(IsTrue(FOutputCustomizationTestAccess::HasMultipleValues(*Customization)));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*Customization);
			Args.OnSubPropertyVariablePicked.Execute(Ref("Position"), { FName("X") }, FAnimNextParamType::GetType<double>());
			ASSERT_THAT(IsTrue(First->Output.HasBinding()));
			ASSERT_THAT(IsTrue(Second->Output.HasBinding()));
			ASSERT_THAT(AreEqual(EUAFBindingTargetType::SubProperty, First->Output.GetBinding()->TargetType));
			ASSERT_THAT(AreEqual(FString(TEXT("X")), Second->Output.GetBinding()->SubPropertyPath.ToString()));
			ASSERT_THAT(IsFalse(FOutputCustomizationTestAccess::HasMultipleValues(*Customization)));
			ASSERT_THAT(AreEqual(FString(TEXT("Position.X")), FOutputCustomizationTestAccess::GetDisplayName(*Customization).ToString()));
			Args.OnSubPropertyVariablePicked.Execute(Ref("Position"), { FName("X"), FName("Missing") }, FAnimNextParamType::GetType<double>());
			ASSERT_THAT(AreEqual(FString(TEXT("X")), First->Output.GetBinding()->SubPropertyPath.ToString()));
			ASSERT_THAT(AreEqual(FString(TEXT("X")), Second->Output.GetBinding()->SubPropertyPath.ToString()));
		});
	}

	TEST_METHOD(TaggedStruct_RestrictsAndStampsTheDestinationType)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFOutputCustomizationTestObject* Object = AddObject();
			GenerateRows();
			ASSERT_THAT(IsNotNull(StructCustomization.Get()));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*StructCustomization);
			Args.OnVariablePicked.Execute(Ref("Output"), FAnimNextParamType::GetType<float>());
			ASSERT_THAT(IsFalse(Object->TaggedStruct.HasBinding()));
			Args.OnVariablePicked.Execute(Ref("Position"), FAnimNextParamType::GetType<FVector>());
			ASSERT_THAT(IsTrue(Object->TaggedStruct.HasBinding()));
			ASSERT_THAT(IsTrue(Object->TaggedStruct.StructClass == TBaseStructure<FVector>::Get()));
		});
	}

	TEST_METHOD(DeclaredType_ComesFromOwnerDefaultForMembersOnly)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFOutputCustomizationTestObject* Object = AddObject();
			Object->Enums.AddDefaulted(2);
			GenerateRows();
			int32 NumElements = 0;
			int32 NumMembers = 0;
			for (const TSharedPtr<Editor::FBindableOutputCustomization>& EnumCustomization : EnumCustomizations)
			{
				const UObject* Declared = FOutputCustomizationTestAccess::GetDeclaredTypeObject(*EnumCustomization);
				if (FOutputCustomizationTestAccess::IsContainerElement(*EnumCustomization))
				{
					++NumElements;
					ASSERT_THAT(IsNull(Declared));
				}
				else
				{
					++NumMembers;
					ASSERT_THAT(IsTrue(Declared == StaticEnum<EUAFVariableScope>()));
				}
			}
			ASSERT_THAT(AreEqual(2, NumElements));
			ASSERT_THAT(AreEqual(1, NumMembers));
		});
	}

	TEST_METHOD(LiveScopeChanges_RefreshValidationWithoutSaving)
	{
		TestCommandBuilder.Do([this]()
		{
			AddObject();
			GenerateRows();
			ASSERT_THAT(IsNotNull(Customization.Get()));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*Customization);
			Args.OnVariablePicked.Execute(Ref("Output"), FAnimNextParamType::GetType<float>());
			UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData(Provider);
			IUAFRigVMVariableInterface* Variable = CastChecked<IUAFRigVMVariableInterface>(EditorData->FindEntry("Output"));
			Variable->SetVariableScope(EUAFVariableScope::Input);
			ASSERT_THAT(AreEqual(UncookedOnly::EBindingValidationResult::VariableNotWritable, FOutputCustomizationTestAccess::GetValidation(*Customization)));
			Variable->SetVariableScope(EUAFVariableScope::Output);
			ASSERT_THAT(AreEqual(UncookedOnly::EBindingValidationResult::Valid, FOutputCustomizationTestAccess::GetValidation(*Customization)));
		});
	}

	TEST_METHOD(Picker_NativeStructMember_AddsStructEntryAndUndoesTogether)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFOutputCustomizationTestObject* Object = AddObject();
			GenerateRows();
			ASSERT_THAT(IsNotNull(Customization.Get()));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*Customization);
			const UScriptStruct* Struct = FUAFTestNativeInternalSharedVariables::StaticStruct();
			Args.OnVariablePicked.Execute(StructRef("NativeInternal", Struct), FAnimNextParamType::GetType<float>());
			ASSERT_THAT(IsTrue(Object->Output.HasBinding()));
			ASSERT_THAT(IsTrue(UncookedOnly::FUtils::HasSharedVariableDependency(System, Struct)));
			ASSERT_THAT(AreEqual(UncookedOnly::EBindingValidationResult::Valid, FOutputCustomizationTestAccess::GetValidation(*Customization)));
			GEditor->UndoTransaction();
			ASSERT_THAT(IsFalse(Object->Output.HasBinding()));
			ASSERT_THAT(IsFalse(UncookedOnly::FUtils::HasSharedVariableDependency(System, Struct)));
			GEditor->RedoTransaction();
			ASSERT_THAT(IsTrue(Object->Output.HasBinding()));
			ASSERT_THAT(IsTrue(UncookedOnly::FUtils::HasSharedVariableDependency(System, Struct)));
		});
	}

	TEST_METHOD(Picker_NativeInputStructMember_IsRejected)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFOutputCustomizationTestObject* Object = AddObject();
			GenerateRows();
			ASSERT_THAT(IsNotNull(Customization.Get()));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*Customization);
			const UScriptStruct* Struct = FUAFTestNativeInputSharedVariables::StaticStruct();
			Args.OnVariablePicked.Execute(StructRef("NativeInput", Struct), FAnimNextParamType::GetType<float>());
			ASSERT_THAT(IsFalse(Object->Output.HasBinding()));
			ASSERT_THAT(IsFalse(UncookedOnly::FUtils::HasSharedVariableDependency(System, Struct)));
		});
	}

	TEST_METHOD(Picker_ContextFilter_IncludesMembersOfUsedNativeStructs)
	{
		TestCommandBuilder.Do([this]()
		{
			AddObject();
			GenerateRows();
			ASSERT_THAT(IsNotNull(Customization.Get()));
			Editor::FVariablePickerArgs Args = FOutputCustomizationTestAccess::MakePicker(*Customization);
			const UScriptStruct* Struct = FUAFTestNativeInternalSharedVariables::StaticStruct();
			const FAnimNextSoftVariableReference Reference = StructRef("NativeInternal", Struct);
			ASSERT_THAT(IsTrue(Args.OnFilterVariable.Execute(Reference) == Editor::EFilterVariableResult::Exclude));
			ASSERT_THAT(IsNotNull(UncookedOnly::FUtils::GetEditorData(System)->AddSharedVariablesStruct(Struct, false, false)));
			ASSERT_THAT(IsTrue(Args.OnFilterVariable.Execute(Reference) == Editor::EFilterVariableResult::Include));
			Args.OnContextSensitivityChanged.ExecuteIfBound(false);
			ASSERT_THAT(IsTrue(Args.OnFilterVariable.Execute(StructRef("NativeInput", FUAFTestNativeInputSharedVariables::StaticStruct())) == Editor::EFilterVariableResult::Include));
		});
	}

	TEST_METHOD(PickerCompatibility_UsesDestinationDirection)
	{
		Editor::FVariablePickerArgs ReadArgs;
		ReadArgs.CompatibleTypes = { FAnimNextParamType::GetType<UObject*>() };
		Editor::FVariablePickerArgs WriteArgs = ReadArgs;
		WriteArgs.bIsOutputBinding = true;
		const FAnimNextParamType DerivedType = FAnimNextParamType::GetType<UUAFSharedVariables*>();
		ASSERT_THAT(IsTrue(ReadArgs.IsTypeCompatible(DerivedType)));
		ASSERT_THAT(IsFalse(WriteArgs.IsTypeCompatible(DerivedType)));
		WriteArgs.CompatibleTypes = { DerivedType };
		ASSERT_THAT(IsTrue(WriteArgs.IsTypeCompatible(FAnimNextParamType::GetType<UObject*>())));
	}
};

} // namespace UE::UAF::Tests

#endif
