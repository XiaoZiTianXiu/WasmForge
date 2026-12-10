// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFBindingDependencyTestData.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "AnimNextTest.h"
#include "Algo/Count.h"
#include "CQTest.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "BindingPropertyUtils.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UncookedOnlyUtils.h"
#include "UObject/UObjectHash.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"

namespace UE::UAF::Tests
{

using EDependencyValidation = UncookedOnly::EBindingValidationResult;
using FDependencyValidation = UncookedOnly::BindingPropertyUtils::Validation;

TEST_CLASS(FUAFBindingDependencyTests, "Animation.UAF.System")
{
	UUAFSystem* System = nullptr;
	UUAFSharedVariables* Provider = nullptr;
	UUAFSharedVariables* Bridge = nullptr;

	BEFORE_EACH()
	{
		System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_BindingDependencies")));
		Provider = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_BindingDependencies")));
		AddVariable(Provider, TEXT("InputValue"), EUAFVariableScope::Input);
		AddVariable(Provider, TEXT("OutputValue"), EUAFVariableScope::Output);
		AddVariable(Provider, TEXT("InternalValue"), EUAFVariableScope::Internal);
		AddVariable(Provider, TEXT("PrivateValue"), EUAFVariableScope::Local);
		IUAFRigVMVariableInterface* Vector = UAFTestsUtilities::AddVariable(
			Provider, FAnimNextParamType::GetType<FVector>(), TEXT("Position"), TEXT("(X=1.0,Y=2.0,Z=3.0)"));
		ASSERT_THAT(IsNotNull(Vector));
		ASSERT_THAT(IsTrue(Vector->SetVariableScope(EUAFVariableScope::Output)));
	}

	AFTER_EACH()
	{
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		if (Bridge)
		{
			ObjectTools::DeleteSingleObject(Bridge);
			Bridge = nullptr;
		}
		if (Provider)
		{
			ObjectTools::DeleteSingleObject(Provider);
			Provider = nullptr;
		}
		FUtils::CleanupAfterTests();
	}

	void AddVariable(UUAFRigVMAsset* Asset, const TCHAR* Name, EUAFVariableScope Scope)
	{
		IUAFRigVMVariableInterface* Entry = UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<float>(), Name, TEXT("1.0"));
		ASSERT_THAT(IsNotNull(Entry));
		ASSERT_THAT(IsTrue(Entry->SetVariableScope(Scope)));
	}

	FUAFPropertyBinding ReadBinding(const TCHAR* Name) const
	{
		FUAFPropertyBinding Binding;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(Name, Provider);
		return Binding;
	}

	FUAFOutputPropertyBinding WriteBinding(const TCHAR* Name) const
	{
		FUAFOutputPropertyBinding Binding;
		Binding.TargetVariable = FAnimNextVariableReference::FromName(Name, Provider);
		return Binding;
	}

	void CheckBoth(EDependencyValidation Expected)
	{
		for (const TCHAR* Name : { TEXT("OutputValue"), TEXT("InternalValue") })
		{
			ASSERT_THAT(AreEqual(Expected, FDependencyValidation::ValidatePropertyBinding(ReadBinding(Name), FAnimNextParamType::GetType<float>(), System)));
			ASSERT_THAT(AreEqual(Expected, FDependencyValidation::ValidateOutputPropertyBinding(WriteBinding(Name), FAnimNextParamType::GetType<float>(), System)));
		}
		ASSERT_THAT(AreEqual(Expected, FDependencyValidation::ValidatePropertyBinding(ReadBinding(TEXT("InputValue")), FAnimNextParamType::GetType<float>(), System)));
	}

	// Gives Provider an entry for System, so any System entry for Provider would be circular.
	void MakeProviderDependOnSystem(UUAFSharedVariablesEntry*& OutEntry)
	{
		OutEntry = UAFTestsUtilities::AddSharedVariables(Provider, System);
		ASSERT_THAT(IsNotNull(OutEntry));
		ASSERT_THAT(IsFalse(UncookedOnly::FUtils::CanAddSharedVariablesReference(UncookedOnly::FUtils::GetEditorData(System), Provider)));
	}

	TEST_METHOD(MissingEntry_IsReportedForBothDirectionsWithoutAddingImports)
	{
		TestCommandBuilder.Do([this]()
		{
			CheckBoth(EDependencyValidation::MissingSharedVariableDependency);
			ASSERT_THAT(IsFalse(UncookedOnly::FUtils::HasSharedVariableDependency(System, Provider)));
			ASSERT_THAT(IsFalse(System->GetReferencedVariableAssets().Contains(Provider)));
			ASSERT_THAT(IsTrue(FDependencyValidation::ResultToText(EDependencyValidation::MissingSharedVariableDependency).ToString().Contains(TEXT("Shared Variables"))));
		});
	}

	TEST_METHOD(CircularEntry_IsReportedAsCircularForBothDirections)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFSharedVariablesEntry* Entry = nullptr;
			ON_SCOPE_EXIT
			{
				if (Entry)
				{
					UUAFRigVMAssetLibrary::RemoveEntry(Provider, Entry, false, false);
				}
			};
			MakeProviderDependOnSystem(Entry);
			ASSERT_THAT(IsNotNull(Entry));
			CheckBoth(EDependencyValidation::CircularSharedVariableDependency);
			ASSERT_THAT(IsTrue(FDependencyValidation::ResultToText(EDependencyValidation::CircularSharedVariableDependency).ToString().Contains(TEXT("circular"))));
		});
	}

	TEST_METHOD(ExplicitEntry_AllowsBothDirectionsWithoutRelaxingScope)
	{
		TestCommandBuilder.Do([this]()
		{
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Provider)));
			CheckBoth(EDependencyValidation::Valid);
			ASSERT_THAT(AreEqual(EDependencyValidation::VariableNotWritable,
				FDependencyValidation::ValidateOutputPropertyBinding(WriteBinding(TEXT("InputValue")), FAnimNextParamType::GetType<float>(), System)));
			ASSERT_THAT(AreEqual(EDependencyValidation::VariableNotVisibleCrossAsset,
				FDependencyValidation::ValidatePropertyBinding(ReadBinding(TEXT("PrivateValue")), FAnimNextParamType::GetType<float>(), System)));
			ASSERT_THAT(AreEqual(EDependencyValidation::VariableNotVisibleCrossAsset,
				FDependencyValidation::ValidateOutputPropertyBinding(WriteBinding(TEXT("PrivateValue")), FAnimNextParamType::GetType<float>(), System)));
		});
	}

	TEST_METHOD(TransitiveEntries_AreSufficientForBothDirections)
	{
		TestCommandBuilder.Do([this]()
		{
			Bridge = CastChecked<UUAFSharedVariables>(UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_DependencyBridge")));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Bridge, Provider)));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Bridge)));
			CheckBoth(EDependencyValidation::Valid);
		});
	}

	TEST_METHOD(RemovedEntry_RejectsBothDirectionsEvenWithStaleCompiledReferences)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFSharedVariablesEntry* Entry = UAFTestsUtilities::AddSharedVariables(System, Provider);
			ASSERT_THAT(IsNotNull(Entry));
			UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData(System);
			IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(EditorData);
			Host->RecompileVM();
			ASSERT_THAT(IsTrue(System->GetReferencedVariableAssets().Contains(Provider)));
			Host->IncrementVMRecompileBracket();
			ON_SCOPE_EXIT
			{
				Host->DecrementVMRecompileBracket();
			};
			const bool bRemoved = UUAFRigVMAssetLibrary::RemoveEntry(System, Entry, false, false);
			ASSERT_THAT(IsTrue(bRemoved));
			ASSERT_THAT(IsTrue(System->GetReferencedVariableAssets().Contains(Provider)));
			CheckBoth(EDependencyValidation::MissingSharedVariableDependency);
		});
	}

	TEST_METHOD(SubProperties_RequireTheRootProviderInBothDirections)
	{
		TestCommandBuilder.Do([this]()
		{
			FUAFPropertyBinding Read = ReadBinding(TEXT("Position"));
			Read.SourceType = EUAFBindingSourceType::SubProperty;
			Read.SubPropertyPath.FromString(TEXT("X"));
			FUAFOutputPropertyBinding Write = WriteBinding(TEXT("Position"));
			Write.TargetType = EUAFBindingTargetType::SubProperty;
			Write.SubPropertyPath.FromString(TEXT("X"));
			ASSERT_THAT(AreEqual(EDependencyValidation::MissingSharedVariableDependency,
				FDependencyValidation::ValidatePropertyBinding(Read, FAnimNextParamType::GetType<double>(), System)));
			ASSERT_THAT(AreEqual(EDependencyValidation::MissingSharedVariableDependency,
				FDependencyValidation::ValidateOutputPropertyBinding(Write, FAnimNextParamType::GetType<double>(), System)));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Provider)));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidatePropertyBinding(Read, FAnimNextParamType::GetType<double>(), System)));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidateOutputPropertyBinding(Write, FAnimNextParamType::GetType<double>(), System)));
		});
	}

	TEST_METHOD(NativeStructs_RequireAnExplicitStructEntry)
	{
		TestCommandBuilder.Do([this]()
		{
			UScriptStruct* Struct = TBaseStructure<FVector>::Get();
			FUAFPropertyBinding Read;
			Read.SourceVariable = FAnimNextVariableReference::FromProperty(Struct->FindPropertyByName(TEXT("X")), Struct);
			FUAFOutputPropertyBinding Write;
			Write.TargetVariable = Read.SourceVariable;
			ASSERT_THAT(AreEqual(EDependencyValidation::MissingSharedVariableDependency,
				FDependencyValidation::ValidatePropertyBinding(Read, FAnimNextParamType::GetType<double>(), System)));
			ASSERT_THAT(AreEqual(EDependencyValidation::MissingSharedVariableDependency,
				FDependencyValidation::ValidateOutputPropertyBinding(Write, FAnimNextParamType::GetType<double>(), System)));
			ASSERT_THAT(IsNotNull(UncookedOnly::FUtils::GetEditorData(System)->AddSharedVariablesStruct(Struct)));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidatePropertyBinding(Read, FAnimNextParamType::GetType<double>(), System)));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidateOutputPropertyBinding(Write, FAnimNextParamType::GetType<double>(), System)));
		});
	}

	static int32 CountSharedVariablesEntries(const UUAFRigVMAssetEditorData* InEditorData)
	{
		TArray<UObject*> Subobjects;
		GetObjectsWithOuter(InEditorData, Subobjects, EGetObjectsFlags::None);
		return Algo::CountIf(Subobjects, [](const UObject* InObject)
		{
			return InObject->IsA<UUAFSharedVariablesEntry>();
		});
	}

	TEST_METHOD(EnsureStructDependency_AddsAMissingEntryOnce)
	{
		TestCommandBuilder.Do([this]()
		{
			UScriptStruct* Struct = TBaseStructure<FVector>::Get();
			FUAFPropertyBinding Read;
			Read.SourceVariable = FAnimNextVariableReference::FromProperty(Struct->FindPropertyByName(TEXT("X")), Struct);
			UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData(System);
			ASSERT_THAT(AreEqual(EDependencyValidation::MissingSharedVariableDependency,
				FDependencyValidation::ValidatePropertyBinding(Read, FAnimNextParamType::GetType<double>(), System)));

			ASSERT_THAT(AreEqual(0, CountSharedVariablesEntries(EditorData)));

			UncookedOnly::FUtils::EnsureSharedVariableStructDependency(EditorData, Struct, false);
			ASSERT_THAT(AreEqual(1, CountSharedVariablesEntries(EditorData)));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidatePropertyBinding(Read, FAnimNextParamType::GetType<double>(), System)));

			UncookedOnly::FUtils::EnsureSharedVariableStructDependency(EditorData, Struct, false);
			ASSERT_THAT(AreEqual(1, CountSharedVariablesEntries(EditorData)));
		});
	}

	TEST_METHOD(EnsureStructDependency_AddsNoEntryForAStructReachedThroughSharedVariables)
	{
		TestCommandBuilder.Do([this]()
		{
			UScriptStruct* Struct = TBaseStructure<FVector>::Get();
			ASSERT_THAT(IsNotNull(UncookedOnly::FUtils::GetEditorData(Provider)->AddSharedVariablesStruct(Struct, false, false)));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Provider)));
			UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData(System);
			ASSERT_THAT(AreEqual(1, CountSharedVariablesEntries(EditorData)));

			UncookedOnly::FUtils::EnsureSharedVariableStructDependency(EditorData, Struct, false);
			ASSERT_THAT(AreEqual(1, CountSharedVariablesEntries(EditorData)));
			ASSERT_THAT(IsTrue(UncookedOnly::FUtils::HasSharedVariableDependency(System, Struct)));
		});
	}

	TEST_METHOD(OwnVariablesAndUnknownOwningContexts_DoNotRequireImports)
	{
		TestCommandBuilder.Do([this]()
		{
			AddVariable(System, TEXT("OwnLocal"), EUAFVariableScope::Local);
			FUAFPropertyBinding Read;
			Read.SourceVariable = FAnimNextVariableReference::FromName(TEXT("OwnLocal"), System);
			FUAFOutputPropertyBinding Write;
			Write.TargetVariable = Read.SourceVariable;
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidatePropertyBinding(Read, FAnimNextParamType::GetType<float>(), System)));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidateOutputPropertyBinding(Write, FAnimNextParamType::GetType<float>(), System)));
			// Chooser validates without a concrete UAF owning asset; do not invent its imports.
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidatePropertyBinding(ReadBinding(TEXT("OutputValue")), FAnimNextParamType::GetType<float>(), nullptr)));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid, FDependencyValidation::ValidateOutputPropertyBinding(WriteBinding(TEXT("OutputValue")), FAnimNextParamType::GetType<float>(), nullptr)));
		});
	}

	TEST_METHOD(OutputPaths_ValidateLiveTypesAndRejectMalformedTargets)
	{
		TestCommandBuilder.Do([this]()
		{
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Provider)));
			FUAFOutputPropertyBinding Binding = WriteBinding(TEXT("Position"));
			Binding.TargetType = EUAFBindingTargetType::SubProperty;
			Binding.SubPropertyPath.FromString(TEXT("X"));
			ASSERT_THAT(AreEqual(EDependencyValidation::Valid,
				FDependencyValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<float>(), System)));
			ASSERT_THAT(AreEqual(FAnimNextParamType::GetType<double>(), FDependencyValidation::GetBindingValueType(Binding)));
			ASSERT_THAT(AreEqual(EDependencyValidation::VariableIncompatible,
				FDependencyValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<FString>(), System)));
			Binding.TargetType = EUAFBindingTargetType::Variable;
			ASSERT_THAT(AreEqual(EDependencyValidation::SubPropertyNotFound,
				FDependencyValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<float>(), System)));
			Binding.TargetType = EUAFBindingTargetType::SubProperty;
			for (const TCHAR* Path : { TEXT(""), TEXT("Missing"), TEXT("X[0]"), TEXT("X.Missing") })
			{
				Binding.SubPropertyPath.FromString(Path);
				ASSERT_THAT(AreEqual(EDependencyValidation::SubPropertyNotFound,
					FDependencyValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<float>(), System)));
			}
			Binding.SubPropertyPath.FromString(TEXT("X"));
			UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData(Provider);
			IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(EditorData);
			Host->IncrementVMRecompileBracket();
			IUAFRigVMVariableInterface* Entry = CastChecked<IUAFRigVMVariableInterface>(EditorData->FindEntry(TEXT("Position")));
			const bool bChanged = Entry->SetType(FAnimNextParamType::GetType<float>());
			const EDependencyValidation Result = FDependencyValidation::ValidateOutputPropertyBinding(
				Binding, FAnimNextParamType::GetType<float>(), System);
			Host->DecrementVMRecompileBracket();
			ASSERT_THAT(IsTrue(bChanged));
			ASSERT_THAT(AreEqual(EDependencyValidation::SubPropertyNotFound, Result));
		});
	}

	// Authors a Run Anim Node whose desc carries InDesc's bindings, without compiling.
	void AddBindingNode(const FUAFBindingDependencyTestNodeDesc& InDesc)
	{
		IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(UncookedOnly::FUtils::GetEditorData(System));
		URigVMController* Controller = Host->GetControllerByName(TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(Controller));
		URigVMUnitNode* Node = Controller->AddUnitNodeFromStructPath(
			TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v2"), TEXT("Execute"), FVector2D::ZeroVector);
		ASSERT_THAT(IsNotNull(Node));
		URigVMPin* Pin = Node->FindPin(TEXT("AnimNode"));
		ASSERT_THAT(IsNotNull(Pin));
		FUAFAnimNodeDescEx Desc;
		Desc.SetBase(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFBindingDependencyTestNodeDesc>(InDesc));
		FString Text;
		FUAFAnimNodeDescEx::StaticStruct()->ExportText(Text, &Desc, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);
		ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(Pin->GetPinPath(), Text, true)));
	}

	void CheckCompilerWarnsWithoutEntry(bool bWrite)
	{
		IRigVMClientHost* Host = CastChecked<IRigVMClientHost>(UncookedOnly::FUtils::GetEditorData(System));
		FUAFBindingDependencyTestNodeDesc Data;
		if (bWrite)
		{
			Data.WriteValue.SetBinding(WriteBinding(TEXT("OutputValue")));
		}
		else
		{
			Data.ReadValue.SetBinding(ReadBinding(TEXT("InputValue")));
		}
		AddBindingNode(Data);
		Host->RecompileVM();
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithWarnings, UUAFRigVMAssetLibrary::GetCompilationState(System)));
		ASSERT_THAT(IsFalse(UncookedOnly::FUtils::HasSharedVariableDependency(System, Provider)));
		ASSERT_THAT(IsFalse(System->GetReferencedVariableAssets().Contains(Provider)));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Provider)));
		Host->RecompileVM();
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, UUAFRigVMAssetLibrary::GetCompilationState(System)));
		ASSERT_THAT(IsTrue(System->GetReferencedVariableAssets().Contains(Provider)));
	}

	TEST_METHOD(ReadBinding_MissingImportIsACompileWarning_NotAnImplicitImport)
	{
		TestCommandBuilder.Do([this]()
		{
			CheckCompilerWarnsWithoutEntry(false);
		});
	}

	TEST_METHOD(WriteBinding_MissingImportIsACompileWarning_NotAnImplicitImport)
	{
		TestCommandBuilder.Do([this]()
		{
			CheckCompilerWarnsWithoutEntry(true);
		});
	}

	TEST_METHOD(CircularBinding_IsACompileWarning)
	{
		TestCommandBuilder.Do([this]()
		{
			UUAFSharedVariablesEntry* Entry = nullptr;
			ON_SCOPE_EXIT
			{
				if (Entry)
				{
					UUAFRigVMAssetLibrary::RemoveEntry(Provider, Entry, false, false);
				}
			};
			MakeProviderDependOnSystem(Entry);
			ASSERT_THAT(IsNotNull(Entry));
			FUAFBindingDependencyTestNodeDesc Data;
			Data.ReadValue.SetBinding(ReadBinding(TEXT("InputValue")));
			Data.WriteValue.SetBinding(WriteBinding(TEXT("OutputValue")));
			AddBindingNode(Data);
			CastChecked<IRigVMClientHost>(UncookedOnly::FUtils::GetEditorData(System))->RecompileVM();
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithWarnings, UUAFRigVMAssetLibrary::GetCompilationState(System)));
		});
	}

	TEST_METHOD(InvalidBindingsWithImports_CompileWithWarnings)
	{
		TestCommandBuilder.Do([this]()
		{
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Provider)));
			FUAFBindingDependencyTestNodeDesc Data;
			Data.WriteValue.SetBinding(WriteBinding(TEXT("InputValue")));
			Data.ReadValue.SetBinding(ReadBinding(TEXT("PrivateValue")));
			AddBindingNode(Data);
			CastChecked<IRigVMClientHost>(UncookedOnly::FUtils::GetEditorData(System))->RecompileVM();
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithWarnings, UUAFRigVMAssetLibrary::GetCompilationState(System)));
		});
	}
};

} // namespace UE::UAF::Tests

#endif
