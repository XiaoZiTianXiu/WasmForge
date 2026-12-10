// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UAF coverage plan: Variables & Bindings. Each test is tagged with the CovIDs it closes.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "UAFVariablesTestTypes.h"

#include "CQTest.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "AnimNextTest.h"
#include "AnimNextStateTreeFactory.h"
#include "BindingPropertyUtils.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraphFactory.h"
#include "IAnimNextUncookedOnlyModule.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UAFLayerStackFactory.h"
#include "UncookedOnlyUtils.h"
#include "Variables/K2Node_AnimNextComponentSetVariable.h"

namespace UE::UAF::Coverage::Variables
{
	using namespace UE::UAF::Coverage::VariablesSystems;

	static const TCHAR* AnimTreeFactoryPath = TEXT("/Script/UAFAnimNodeEditor.UAFAnimTreeAssetFactory");

	struct FNamedAsset
	{
		const TCHAR* Label;
		UUAFRigVMAsset* Asset;
	};

TEST_CLASS(FUAFVariablesTests, "Animation.UAF.Coverage.Variables")
{
	TArray<UObject*> Assets;
	FCoverageGameWorld World;

	// These tests create trait-based content.
	// a.UAF.AnimGraph.HideTraitNodes blocks trait-based content by default.
	TOptional<UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride> AllowTraitNodes;

	BEFORE_EACH()
	{
		AllowTraitNodes.Emplace(false);
	}

	AFTER_EACH()
	{
		World.Destroy();
		DeleteAssets(Assets);
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		AllowTraitNodes.Reset();
	}

	template<typename T>
	T* Track(T* InAsset)
	{
		Assets.Add(InAsset);
		return InAsset;
	}

	UUAFRigVMAsset* MakeStateTree(const TCHAR* InName) { return Track(CreateAssetWithFactoryClass(UAnimNextStateTreeFactory::StaticClass(), InName)); }
	UUAFRigVMAsset* MakeAnimGraph(const TCHAR* InName) { return Track(CreateAssetWithFactoryClass(UUAFAnimGraphFactory::StaticClass(), InName)); }
	UUAFRigVMAsset* MakeLayerStack(const TCHAR* InName) { return Track(CreateAssetWithFactoryClass(UUAFLayerStackFactory::StaticClass(), InName)); }
	UUAFRigVMAsset* MakeAnimTree(const TCHAR* InName) { return Track(CreateAssetWithFactoryPath(AnimTreeFactoryPath, InName)); }

	// CovID: G1-003 - New variable defaults to Internal in Shared Variables and Local in System/State Tree/Anim Tree
	// Docs mismatch: DOC-052/DOC-255 say System/State Tree/Anim Tree default to Local. The add path sets Internal on
	// every asset type ("Input is opt-in per variable", AnimNextRigVMAssetEditorData.cpp AddVariable ->
	// SetVariableScope(Internal)), and the outliner's Add Variable command calls the same AddVariable.
	TEST_METHOD(DefaultScope_NewVariable_IsInternalOnEveryAssetType)
	{
		const FNamedAsset Hosts[] =
		{
			{ TEXT("SharedVariables"), Track(CreateSharedVariables(TEXT("SV_CovDefaults"))) },
			{ TEXT("System"), Track(CreateSystem(TEXT("SYS_CovDefaults"))) },
			{ TEXT("StateTree"), MakeStateTree(TEXT("ST_CovDefaults")) },
			{ TEXT("AnimGraph"), MakeAnimGraph(TEXT("AG_CovDefaults")) },
			{ TEXT("AnimTree"), MakeAnimTree(TEXT("AT_CovDefaults")) },
			{ TEXT("LayerStack"), MakeLayerStack(TEXT("LS_CovDefaults")) },
		};
		for (const FNamedAsset& Host : Hosts)
		{
			ASSERT_THAT(IsNotNull(Host.Asset, *FString::Printf(TEXT("%s asset creation failed"), Host.Label)));
			UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(Host.Asset, FAnimNextParamType::GetType<float>(), TEXT("NewVariable"), TEXT("1.0"));
			ASSERT_THAT(IsNotNull(Entry, *FString::Printf(TEXT("%s: AddVariable failed"), Host.Label)));
			IUAFRigVMVariableInterface* Variable = Entry;
			ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, Variable->GetVariableScope(), *FString::Printf(TEXT("%s: new variable scope"), Host.Label)));
		}
	}

	// CovID: G1-004 - Scope refuses Input/Output in State Tree, Anim Tree, Layer Stack (Chooser has no UAF variables)
	TEST_METHOD(InputOutputScope_RefusedOutsideSystemAndSharedVariables)
	{
		const FNamedAsset Refusing[] =
		{
			{ TEXT("StateTree"), MakeStateTree(TEXT("ST_CovScopes")) },
			{ TEXT("AnimGraph"), MakeAnimGraph(TEXT("AG_CovScopes")) },
			{ TEXT("AnimTree"), MakeAnimTree(TEXT("AT_CovScopes")) },
			{ TEXT("LayerStack"), MakeLayerStack(TEXT("LS_CovScopes")) },
		};
		// Two refusals (Input, Output) per asset, each logged
		TestRunner->AddExpectedError(TEXT("is not allowed on asset type"), EAutomationExpectedErrorFlags::Contains, UE_ARRAY_COUNT(Refusing) * 2);
		for (const FNamedAsset& Host : Refusing)
		{
			ASSERT_THAT(IsNotNull(Host.Asset, *FString::Printf(TEXT("%s asset creation failed"), Host.Label)));
			UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(Host.Asset, FAnimNextParamType::GetType<float>(), TEXT("V"), TEXT("1.0"));
			ASSERT_THAT(IsNotNull(Entry));
			IUAFRigVMVariableInterface* Variable = Entry;
			ASSERT_THAT(IsFalse(Variable->SetVariableScope(EUAFVariableScope::Input), *FString::Printf(TEXT("%s accepted Input"), Host.Label)));
			ASSERT_THAT(IsFalse(Variable->SetVariableScope(EUAFVariableScope::Output), *FString::Printf(TEXT("%s accepted Output"), Host.Label)));
			ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, Variable->GetVariableScope()));
			// Local stays available
			ASSERT_THAT(IsTrue(Variable->SetVariableScope(EUAFVariableScope::Local)));
		}

		// Control: System and Shared Variables accept both
		const FNamedAsset Accepting[] =
		{
			{ TEXT("System"), Track(CreateSystem(TEXT("SYS_CovScopes"))) },
			{ TEXT("SharedVariables"), Track(CreateSharedVariables(TEXT("SV_CovScopes"))) },
		};
		for (const FNamedAsset& Host : Accepting)
		{
			IUAFRigVMVariableInterface* Variable = UAFTestsUtilities::AddVariable(Host.Asset, FAnimNextParamType::GetType<float>(), TEXT("V"), TEXT("1.0"));
			ASSERT_THAT(IsNotNull(Variable));
			ASSERT_THAT(IsTrue(Variable->SetVariableScope(EUAFVariableScope::Input), *FString::Printf(TEXT("%s refused Input"), Host.Label)));
			ASSERT_THAT(AreEqual(EUAFVariableScope::Input, Variable->GetVariableScope(), *FString::Printf(TEXT("%s: Input scope did not stick"), Host.Label)));
			ASSERT_THAT(IsTrue(Variable->SetVariableScope(EUAFVariableScope::Output), *FString::Printf(TEXT("%s refused Output"), Host.Label)));
		}
	}

	// CovID: G1-013 - Arrays one level only: single-level arrays of float/object/struct compile; nested arrays refused
	TEST_METHOD(NestedArray_RefusedWhileSingleLevelArraysCompile)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovArrays")));
		ASSERT_THAT(IsNotNull(System));

		const FAnimNextParamType FloatArray(EPropertyBagPropertyType::Float, EPropertyBagContainerType::Array);
		const FAnimNextParamType ObjectArray(EPropertyBagPropertyType::Object, EPropertyBagContainerType::Array, UObject::StaticClass());
		const FAnimNextParamType StructArray(EPropertyBagPropertyType::Struct, EPropertyBagContainerType::Array, TBaseStructure<FVector>::Get());
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FloatArray, TEXT("Floats"))));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, ObjectArray, TEXT("Objects"))));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, StructArray, TEXT("Structs"))));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));
		ASSERT_THAT(IsNotNull(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Structs"))));

		// FAnimNextParamType has a single container slot, so an array of arrays cannot be expressed through the type,
		// the script API (add_variable takes one EPropertyBagContainerType) or the pin type picker. The only route that
		// sees a nested RigVM type, FAnimNextParamType::FromRigVMTemplateArgument, ensures "Unsupported type" (ParamType.cpp:158)
		// and yields an invalid type - not called here to keep the ensure out of the run. An invalid type is refused gracefully.
		const FAnimNextParamType Nested;
		ASSERT_THAT(IsFalse(Nested.IsValid()));
		TestRunner->AddExpectedError(TEXT("Cannot add a variable to this asset"), EAutomationExpectedErrorFlags::Contains, 1);
		ASSERT_THAT(IsNull(UAFTestsUtilities::AddVariable(System, Nested, TEXT("Nested"))));
		ASSERT_THAT(IsNull(UAFTestsUtilities::FindEntryByName(System, TEXT("Nested"))));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));
	}

	// CovID: G1-010 - Overlapping names from two imported Shared Variables error on compile, clear after rename, return on undo
	TEST_METHOD(OverlappingImportedNames_ErrorClearsAfterRename_UndoReintroduces)
	{
		UUAFSharedVariables* SVA = Track(CreateSharedVariables(TEXT("SV_CovCollideA")));
		UUAFSharedVariables* SVB = Track(CreateSharedVariables(TEXT("SV_CovCollideB")));
		ASSERT_THAT(IsNotNull(AddFloat(SVA, TEXT("Speed"), TEXT("1.0"), EUAFVariableScope::Internal)));
		ASSERT_THAT(IsNotNull(AddFloat(SVB, TEXT("Speed"), TEXT("2.0"), EUAFVariableScope::Internal)));
		Recompile(SVA);
		Recompile(SVB);

		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovCollide")));
		TestRunner->AddExpectedError(TEXT("has an overlapping name"), EAutomationExpectedErrorFlags::Contains, 0);
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SVA)));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SVB)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, CompileState(System), TEXT("Two imports defining Speed must fail the importer's compile")));

		UAnimNextVariableEntry* SpeedB = Cast<UAnimNextVariableEntry>(UAFTestsUtilities::FindEntryByName(SVB, TEXT("Speed")));
		ASSERT_THAT(IsNotNull(SpeedB));
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCovVariables", "RenameSpeed", "Rename Speed"));
			UE::UAF::UncookedOnly::FUtils::RenameVariable(SpeedB, TEXT("SpeedB"), true, false);
		}
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(SVB, TEXT("SpeedB"))));
		Recompile(SVB);
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System), TEXT("Renaming the collision away must compile clean")));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(SVB, TEXT("Speed")), TEXT("Undo restores the colliding name")));
		Recompile(SVB);
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, CompileState(System), TEXT("Undoing the rename re-introduces the collision error")));
	}

	// CovID: G1-041 - SV importing another SV exposes transitive variables; a cycle is refused with a message
	TEST_METHOD(NestedSharedVariables_TransitiveVisible_CycleRefused)
	{
		UUAFSharedVariables* SVB = Track(CreateSharedVariables(TEXT("SV_CovNestedB")));
		ASSERT_THAT(IsNotNull(AddFloat(SVB, TEXT("Deep"), TEXT("3.0"), EUAFVariableScope::Input)));
		Recompile(SVB);
		UUAFSharedVariables* SVA = Track(CreateSharedVariables(TEXT("SV_CovNestedA")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(SVA, SVB)));
		Recompile(SVA);

		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovNested")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SVA)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));

		// A binding in the System to SV_B's variable validates through SV_A
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("Deep"), SVB);
		ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::BindingPropertyUtils::Validation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), System) == UE::UAF::UncookedOnly::EBindingValidationResult::Valid));

		// And the running System reads it
		ASSERT_THAT(IsTrue(World.Create(TEXT("CovNestedWorld"))));
		AActor* Actor = nullptr;
		UUAFComponent* Component = SpawnUAFActor(World.World, System, true, Actor);
		ASSERT_THAT(IsNotNull(Component));
		float Deep = 0.0f;
		ASSERT_THAT(IsTrue(Component->GetVariable(FUAFInputVariableReference::FromName(TEXT("Deep"), SVB), Deep)));
		ASSERT_THAT(IsNear(3.0f, Deep, UE_KINDA_SMALL_NUMBER));

		// Closing the loop B -> A is refused, with a message and no recursion
		FString Error;
		ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::FUtils::CanAddSharedVariablesReference(UE::UAF::UncookedOnly::FUtils::GetEditorData(SVB), SVA, &Error)));
		ASSERT_THAT(IsTrue(Error.Contains(TEXT("circular reference"))));
		TestRunner->AddExpectedError(TEXT("Circular reference detected"), EAutomationExpectedErrorFlags::Contains, 1);
		ASSERT_THAT(IsNull(UAFTestsUtilities::AddSharedVariables(SVB, SVA)));
		Recompile(SVB);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(SVB)));
	}

	// CovID: G1-043 - Make Entry Public / Make Entry Private (Internal <-> Local, the scopes the outliner commands set) with undo
	// The outliner commands (FCommonOutlinerMode::SetEntryExportScopesOnSelection) need a live outliner selection; this
	// drives the same SetExportScope call inside a transaction, then asserts importer bindability and undo/redo.
	TEST_METHOD(MakeEntryPublicPrivate_TogglesCrossAssetBindability_WithUndo)
	{
		using namespace UE::UAF::UncookedOnly;
		UUAFSharedVariables* PrivProvider = Track(CreateSharedVariables(TEXT("SV_CovPublicPrivate")));
		ASSERT_THAT(IsNotNull(AddFloat(PrivProvider, TEXT("Priv"), TEXT("1.0"), EUAFVariableScope::Local)));
		Recompile(PrivProvider);
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovPublicPrivate")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, PrivProvider)));

		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("Priv"), PrivProvider);
		auto IsBindable = [&]() { return BindingPropertyUtils::Validation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), System) == EBindingValidationResult::Valid; };
		auto Scope = [&]() { return FindVariable(PrivProvider, TEXT("Priv"))->GetVariableScope(); };

		ASSERT_THAT(IsFalse(IsBindable(), TEXT("A private entry must not be bindable from an importer")));

		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCovVariables", "MakePublic", "Make Entry Public"));
			ASSERT_THAT(IsTrue(FindVariable(PrivProvider, TEXT("Priv"))->SetVariableScope(EUAFVariableScope::Internal)));
		}
		ASSERT_THAT(IsTrue(IsBindable(), TEXT("Make Entry Public makes the entry bindable")));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(EUAFVariableScope::Local, Scope()));
		ASSERT_THAT(IsFalse(IsBindable(), TEXT("Undo of Make Entry Public restores private")));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, Scope()));
		ASSERT_THAT(IsTrue(IsBindable()));

		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCovVariables", "MakePrivate", "Make Entry Private"));
			ASSERT_THAT(IsTrue(FindVariable(PrivProvider, TEXT("Priv"))->SetVariableScope(EUAFVariableScope::Local)));
		}
		ASSERT_THAT(IsFalse(IsBindable(), TEXT("Make Entry Private hides the entry again")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, Scope()));
		ASSERT_THAT(IsTrue(IsBindable()));
	}

	// CovID: G1-044 - Create Shared Variables from selection moves the variables, imports the new SV, rewires graph nodes; undo restores
	// Mirrors FVariablesOutlinerMode::CreateSharedVariablesAssets minus its save-asset dialog.
	TEST_METHOD(CreateSharedVariablesFromSelection_MovesAndRewires_UndoRestores)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovCreateSV")));
		for (const TCHAR* Name : { TEXT("Speed"), TEXT("Gait"), TEXT("Facing") })
		{
			ASSERT_THAT(IsNotNull(AddFloat(System, Name, TEXT("1.0"), EUAFVariableScope::Internal)));
		}
		// The graph reads all three (Output Out = Speed + Gait so the reads are live)
		ASSERT_THAT(IsNotNull(AddFloat(System, TEXT("Out"), TEXT("0.0"), EUAFVariableScope::Output)));
		URigVMController* Controller = GetMainController(System);
		URigVMUnitNode* Event = FindEventNode(Controller->GetGraph(), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		URigVMVariableNode* GetSpeed = Controller->AddVariableNode(TEXT("Speed"), TEXT("float"), nullptr, true, FString(), FVector2D(0, 200), TEXT("GetSpeed"), false);
		URigVMVariableNode* GetGait = Controller->AddVariableNode(TEXT("Gait"), TEXT("float"), nullptr, true, FString(), FVector2D(0, 300), TEXT("GetGait"), false);
		URigVMVariableNode* GetFacing = Controller->AddVariableNode(TEXT("Facing"), TEXT("float"), nullptr, true, FString(), FVector2D(0, 400), TEXT("GetFacing"), false);
		URigVMUnitNode* Add = Controller->AddUnitNodeFromStructPath(TEXT("/Script/RigVM.RigVMFunction_MathFloatAdd"), TEXT("Execute"), FVector2D(200, 200), TEXT("AddNode"), false);
		URigVMVariableNode* SetOut = Controller->AddVariableNode(TEXT("Out"), TEXT("float"), nullptr, false, FString(), FVector2D(400, 0), TEXT("SetOut"), false);
		ASSERT_THAT(IsTrue(Event && GetSpeed && GetGait && GetFacing && Add && SetOut));
		CA_ASSUME(Event != nullptr);
		ASSERT_THAT(IsTrue(Controller->AddLink(TEXT("GetSpeed.Value"), TEXT("AddNode.A"), false)));
		ASSERT_THAT(IsTrue(Controller->AddLink(TEXT("GetGait.Value"), TEXT("AddNode.B"), false)));
		ASSERT_THAT(IsTrue(Controller->AddLink(TEXT("AddNode.Result"), TEXT("SetOut.Value"), false)));
		ASSERT_THAT(IsTrue(Controller->AddLink(Event->GetName() + TEXT(".ExecuteContext"), TEXT("SetOut.ExecuteContext"), false)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));
		UE::UAF::Tests::FUtils::CleanupAfterTests(); // start from an empty undo buffer

		UUAFSharedVariables* NewSV = nullptr;
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCovVariables", "CreateSV", "Creating new Shared Variables Asset"));
			NewSV = Track(CreateSharedVariables(TEXT("SV_CovNew")));
			ASSERT_THAT(IsNotNull(NewSV));
			for (const TCHAR* Name : { TEXT("Speed"), TEXT("Gait") })
			{
				UAnimNextVariableEntry* Entry = Cast<UAnimNextVariableEntry>(UAFTestsUtilities::FindEntryByName(System, Name));
				ASSERT_THAT(IsNotNull(Entry));
				IUAFRigVMVariableInterface* Variable = Entry;
				Variable->SetVariableScope(EUAFVariableScope::Internal);
				ASSERT_THAT(IsNotNull(UE::UAF::UncookedOnly::FUtils::MoveVariableToAsset(Entry, NewSV)));
			}
			// As the command does: re-add the import for every outer. MoveVariableToAsset already added it, so this logs
			// "Shared variables already referenced" (a spurious error the real command also emits).
			TestRunner->AddExpectedError(TEXT("Shared variables already referenced"), EAutomationExpectedErrorFlags::Contains, 0);
			UE::UAF::UncookedOnly::FUtils::GetEditorData(System)->AddSharedVariables(NewSV);
		}

		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(NewSV, TEXT("Speed"))));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(NewSV, TEXT("Gait"))));
		ASSERT_THAT(IsNull(UAFTestsUtilities::FindEntryByName(System, TEXT("Speed"))));
		ASSERT_THAT(IsNull(UAFTestsUtilities::FindEntryByName(System, TEXT("Gait"))));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(System, TEXT("Facing"))));
		ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::FUtils::HasSharedVariablesReference(UE::UAF::UncookedOnly::FUtils::GetEditorData(System), NewSV)));
		Recompile(NewSV);
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System), TEXT("Graph reads must be rewired to the shared variables")));
		ASSERT_THAT(IsNull(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Speed")), TEXT("Speed no longer lives on the System")));
		ASSERT_THAT(IsTrue(System->GetReferencedVariableAssets().Contains(NewSV)));

#if UAF_COVERAGE_KNOWN_BUGS
		// KNOWN BUG: undoing Create Shared Variables crashes the editor.
		// Symptom: fatal "Cast of nullptr to UAFRigVMAssetEditorData failed" (CastChecked in FUtils::GetEditorData) from
		// FModule::GetVariableGuidByName (AnimNextUncookedOnlyModule.cpp:67) <- FAnimNextVariableReference::FromName <-
		// UUAFRigVMAssetEditorData::ForEachVariableReference <- GetAssetRegistryTags <- RecompileVM, during UTransBuffer::Undo.
		// The new SV (and its EditorData) is created inside the transaction, exactly as FVariablesOutlinerMode::
		// CreateSharedVariablesAssets does, so undo nulls the SV's EditorData while the System still references it.
		// Repro: System with Speed/Gait read in the graph -> select both -> Create Shared Variables -> Ctrl+Z.
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(System, TEXT("Speed")), TEXT("Undo restores the local Speed")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(System, TEXT("Gait")), TEXT("Undo restores the local Gait")));
		ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::FUtils::HasSharedVariablesReference(UE::UAF::UncookedOnly::FUtils::GetEditorData(System), NewSV)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));
		ASSERT_THAT(IsNotNull(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Speed"))));
#endif // UAF_COVERAGE_KNOWN_BUGS
	}

	// Undo/redo of one edit on InAsset: OpName performs the edit in its own transaction, Check(bool bAfter) asserts the state
	bool UndoRedoOp(UUAFRigVMAsset* InAsset, const TCHAR* InOpName, TFunctionRef<void()> InOp, TFunctionRef<bool(bool)> InIsAfter)
	{
		{
			FScopedTransaction Transaction(FText::FromString(InOpName));
			InOp();
		}
		if (!Assert.IsTrue(InIsAfter(true), *FString::Printf(TEXT("%s: %s not applied"), *InAsset->GetName(), InOpName)))
		{
			return false;
		}
		if (!Assert.IsTrue(GEditor->UndoTransaction(), InOpName))
		{
			return false;
		}
		if (!Assert.IsTrue(InIsAfter(false), *FString::Printf(TEXT("%s: undo of %s did not restore"), *InAsset->GetName(), InOpName)))
		{
			return false;
		}
		if (!Assert.IsTrue(GEditor->RedoTransaction(), InOpName))
		{
			return false;
		}
		if (!Assert.IsTrue(InIsAfter(true), *FString::Printf(TEXT("%s: redo of %s did not re-apply"), *InAsset->GetName(), InOpName)))
		{
			return false;
		}
		return true;
	}

	// CovID: G1-053 - Undo/redo of add, delete, rename, retype, scope change, default value and category on SV and System
	TEST_METHOD(VariableEdits_UndoRedo_RestoreExactState)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovUndo")));
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovUndo")));
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		for (UUAFRigVMAsset* Asset : { static_cast<UUAFRigVMAsset*>(SV), static_cast<UUAFRigVMAsset*>(System) })
		{
			UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(Asset);
			auto Var = [Asset](const TCHAR* InName) { return FindVariable(Asset, InName); };
			auto CountVariables = [&Var]()
			{
				return (Var(TEXT("A")) != nullptr ? 1 : 0) + (Var(TEXT("B")) != nullptr ? 1 : 0);
			};

			ASSERT_THAT(IsTrue(UndoRedoOp(Asset, TEXT("Add"), [&]() { EditorData->AddVariable(TEXT("A"), FAnimNextParamType::GetType<float>(), TEXT("1.0"), true, false); },
				[&](bool bAfter) { return (Var(TEXT("A")) != nullptr) == bAfter && CountVariables() == (bAfter ? 1 : 0); })));

			ASSERT_THAT(IsTrue(UndoRedoOp(Asset, TEXT("Rename"), [&]() { UE::UAF::UncookedOnly::FUtils::RenameVariable(Cast<UAnimNextVariableEntry>(UAFTestsUtilities::FindEntryByName(Asset, TEXT("A"))), TEXT("B"), true, false); },
				[&](bool bAfter) { return (Var(TEXT("B")) != nullptr) == bAfter && (Var(TEXT("A")) != nullptr) == !bAfter && CountVariables() == 1; })));

			ASSERT_THAT(IsTrue(UndoRedoOp(Asset, TEXT("Retype"), [&]() { UE::UAF::UncookedOnly::FUtils::SetVariableType(Cast<UAnimNextVariableEntry>(UAFTestsUtilities::FindEntryByName(Asset, TEXT("B"))), FAnimNextParamType::GetType<int32>(), true, false); },
				[&](bool bAfter) { return Var(TEXT("B")) && Var(TEXT("B"))->GetType() == (bAfter ? FAnimNextParamType::GetType<int32>() : FAnimNextParamType::GetType<float>()); })));

			ASSERT_THAT(IsTrue(UndoRedoOp(Asset, TEXT("Default"), [&]() { Var(TEXT("B"))->SetDefaultValueFromString(TEXT("5"), true); },
				[&](bool bAfter) { FString Value; return Var(TEXT("B")) && Var(TEXT("B"))->GetDefaultValueString(Value) && (Value == TEXT("5")) == bAfter; })));

			ASSERT_THAT(IsTrue(UndoRedoOp(Asset, TEXT("Scope"), [&]() { Var(TEXT("B"))->SetVariableScope(EUAFVariableScope::Local, true); },
				[&](bool bAfter) { return Var(TEXT("B")) && Var(TEXT("B"))->GetVariableScope() == (bAfter ? EUAFVariableScope::Local : EUAFVariableScope::Internal); })));

			ASSERT_THAT(IsTrue(UndoRedoOp(Asset, TEXT("Category"), [&]() { Var(TEXT("B"))->SetVariableCategory(TEXT("Locomotion"), true); },
				[&](bool bAfter) { return Var(TEXT("B")) && (FString(Var(TEXT("B"))->GetVariableCategory()) == TEXT("Locomotion")) == bAfter; })));

			ASSERT_THAT(IsTrue(UndoRedoOp(Asset, TEXT("Delete"), [&]() { UUAFRigVMAssetLibrary::RemoveEntry(Asset, UAFTestsUtilities::FindEntryByName(Asset, TEXT("B")), true, false); },
				[&](bool bAfter) { return (Var(TEXT("B")) == nullptr) == bAfter && CountVariables() == (bAfter ? 0 : 1); })));

			// After the final redo the asset is empty again and compiles clean, with no orphan entries
			ASSERT_THAT(AreEqual(0, CountVariables()));
			Recompile(Asset);
			ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(Asset)));
		}
	}

	// CovID: G1-040 - An SV edit propagates to every importer type (System, State Tree, Anim Graph, Anim Tree) and recompiles it
	// Chooser tables are not UAF variable importers, so they are out of this test.
	TEST_METHOD(SharedVariablesEdit_RecompilesEveryImporterType)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovPropagate")));
		ASSERT_THAT(IsNotNull(AddFloat(SV, TEXT("A"), TEXT("1.0"), EUAFVariableScope::Internal)));
		Recompile(SV);

		const FNamedAsset Importers[] =
		{
			{ TEXT("System"), Track(CreateSystem(TEXT("SYS_CovPropagate"))) },
			{ TEXT("StateTree"), MakeStateTree(TEXT("ST_CovPropagate")) },
			{ TEXT("AnimGraph"), MakeAnimGraph(TEXT("AG_CovPropagate")) },
			{ TEXT("AnimTree"), MakeAnimTree(TEXT("AT_CovPropagate")) },
		};
		for (const FNamedAsset& Importer : Importers)
		{
			ASSERT_THAT(IsNotNull(Importer.Asset, Importer.Label));
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Importer.Asset, SV), *FString::Printf(TEXT("%s could not import the SV"), Importer.Label)));
			Recompile(Importer.Asset);
		}

		TSet<UUAFRigVMAsset*> Compiled;
		const FDelegateHandle Handle = UUAFRigVMAsset::OnCompileJobFinished().AddLambda([&Compiled](UUAFRigVMAsset* InAsset) { Compiled.Add(InAsset); });
		ON_SCOPE_EXIT { UUAFRigVMAsset::OnCompileJobFinished().Remove(Handle); };

		ASSERT_THAT(IsNotNull(AddFloat(SV, TEXT("B"), TEXT("2.0"), EUAFVariableScope::Internal)));

		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("B"), SV);
		for (const FNamedAsset& Importer : Importers)
		{
			ASSERT_THAT(IsTrue(Compiled.Contains(Importer.Asset), *FString::Printf(TEXT("%s was not recompiled by the SV edit"), Importer.Label)));
			ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get().DoesAssetVariablesRequireCompilation(Importer.Asset), *FString::Printf(TEXT("%s left stale"), Importer.Label)));
			ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::BindingPropertyUtils::Validation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Importer.Asset) == UE::UAF::UncookedOnly::EBindingValidationResult::Valid,
				*FString::Printf(TEXT("%s cannot bind the new variable"), Importer.Label)));
		}
	}

	// Validates a Blueprint UAF Set Variable node targeting InReference with a Value pin of InPinType. Returns the error count.
	int32 ValidateSetVariableNode(const FAnimNextVariableReference& InReference, const FAnimNextParamType& InPinType, FString& OutMessages)
	{
		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_CovSetVariable")), BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		if (Blueprint == nullptr)
		{
			OutMessages = TEXT("Blueprint creation failed");
			return -1;
		}
		Assets.Add(Blueprint);
		UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
		UK2Node_AnimNextComponentSetVariable* Node = NewObject<UK2Node_AnimNextComponentSetVariable>(Graph);
		Graph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();

		UEdGraphPin* VariablePin = Node->FindPin(TEXT("Variable"));
		UEdGraphPin* ValuePin = Node->FindPin(TEXT("Value"));
		if (VariablePin == nullptr || ValuePin == nullptr)
		{
			OutMessages = TEXT("Set Variable node pins missing");
			return -1;
		}
		FString ReferenceText;
		FAnimNextVariableReference::StaticStruct()->ExportText(ReferenceText, &InReference, nullptr, nullptr, PPF_None, nullptr);
		VariablePin->DefaultValue = ReferenceText;
		ValuePin->PinType = UE::UAF::UncookedOnly::FUtils::GetPinTypeFromParamType(InPinType);

		FCompilerResultsLog Log;
		Log.SetSilentMode(true);
		static_cast<UEdGraphNode*>(Node)->ValidateNodeDuringCompilation(Log);
		for (const TSharedRef<FTokenizedMessage>& Message : Log.Messages)
		{
			OutMessages += Message->ToText().ToString() + TEXT("\n");
		}
		return Log.NumErrors;
	}

	// CovID: G1-034 - BP Set Variable node refuses a non-Input variable and a lossy pin type at BP compile; exact Input compiles
	// Docs mismatch (DOC-351 says exact pin type required): a promoting pin (float pin into a double variable) is accepted,
	// only incompatible or lossy pins error (K2Node_AnimNextComponentSetVariable.cpp ValidateNodeDuringCompilation).
	TEST_METHOD(BlueprintSetVariable_ValidatesScopeAndType)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovBPSet")));
		ASSERT_THAT(IsNotNull(AddFloat(SV, TEXT("InternalVar"), TEXT("1.0"), EUAFVariableScope::Internal)));
		ASSERT_THAT(IsNotNull(AddFloat(SV, TEXT("InputFloat"), TEXT("1.0"), EUAFVariableScope::Input)));
		IUAFRigVMVariableInterface* InputDouble = UAFTestsUtilities::AddVariable(SV, FAnimNextParamType::GetType<double>(), TEXT("InputDouble"), TEXT("1.0"));
		ASSERT_THAT(IsNotNull(InputDouble));
		ASSERT_THAT(IsTrue(InputDouble->SetVariableScope(EUAFVariableScope::Input)));
		Recompile(SV);

		FString Messages;
		int32 Errors = ValidateSetVariableNode(FAnimNextVariableReference::FromName(TEXT("InternalVar"), SV), FAnimNextParamType::GetType<float>(), Messages);
		ASSERT_THAT(IsTrue(Errors >= 1, *FString::Printf(TEXT("Internal target must error: %s"), *Messages)));
		ASSERT_THAT(IsTrue(Messages.Contains(TEXT("is not Input scope")), *Messages));

		Messages.Reset();
		Errors = ValidateSetVariableNode(FAnimNextVariableReference::FromName(TEXT("InputFloat"), SV), FAnimNextParamType::GetType<double>(), Messages);
		ASSERT_THAT(IsTrue(Errors >= 1 && Messages.Contains(TEXT("mismatched type")), *FString::Printf(TEXT("double pin into float variable must error: %s"), *Messages)));

		Messages.Reset();
		Errors = ValidateSetVariableNode(FAnimNextVariableReference::FromName(TEXT("InputFloat"), SV), FAnimNextParamType::GetType<FVector>(), Messages);
		ASSERT_THAT(IsTrue(Errors >= 1 && Messages.Contains(TEXT("mismatched type")), *FString::Printf(TEXT("vector pin into float variable must error: %s"), *Messages)));

		Messages.Reset();
		Errors = ValidateSetVariableNode(FAnimNextVariableReference::FromName(TEXT("InputDouble"), SV), FAnimNextParamType::GetType<float>(), Messages);
		ASSERT_THAT(AreEqual(0, Errors, *FString::Printf(TEXT("float pin into double variable is a promotion and must compile: %s"), *Messages)));

		Messages.Reset();
		Errors = ValidateSetVariableNode(FAnimNextVariableReference::FromName(TEXT("InputFloat"), SV), FAnimNextParamType::GetType<float>(), Messages);
		ASSERT_THAT(AreEqual(0, Errors, *FString::Printf(TEXT("exact Input target must compile: %s"), *Messages)));
	}

	// ---- Runtime binding tests: a Modify Curve node whose CurveValue (constant 0.25) is bound to SV.CurveVar (0.75) ----

	static constexpr float BoundValue = 0.75f;
	static constexpr float ConstantValue = 0.25f;
	UUAFSharedVariables* Provider = nullptr;
	UUAFSystem* BoundSystem = nullptr;

	void BuildBoundCurveSystem(bool bInImport)
	{
		USkeletalMesh* Mesh = LoadTestSkeletalMesh();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Sequence = MakeTestSequence(Mesh->GetSkeleton());

		Provider = Track(CreateSharedVariables(TEXT("SV_CovBinding")));
		ASSERT_THAT(IsNotNull(AddFloat(Provider, TEXT("CurveVar"), TEXT("0.75"), EUAFVariableScope::Internal)));
		Recompile(Provider);

		BoundSystem = Track(CreateSystem(TEXT("SYS_CovBinding")));
		if (bInImport)
		{
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(BoundSystem, Provider)));
		}
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("CurveVar"), Provider);
		FString RunNodeName;
		ASSERT_THAT(AreEqual(FString(), BuildAnimNodeSystem(BoundSystem, MakeModifyCurveDesc(TEXT("CovCurve"), ConstantValue, &Binding, MakeSequencePlayerDesc(Sequence)), RunNodeName)));
		Recompile(BoundSystem);
	}

	// Spawns a fresh runner for the current compile of BoundSystem, ticks and reads the curve
	void RunBoundSystem(float& OutValue, bool& bOutFound)
	{
		if (World.World == nullptr)
		{
			ASSERT_THAT(IsTrue(World.Create(TEXT("CovBindingWorld"))));
		}
		AActor* Actor = nullptr;
		UUAFComponent* Component = SpawnUAFActor(World.World, BoundSystem, true, Actor);
		ASSERT_THAT(IsNotNull(Component));
		World.Tick(3);
		bool bTaskRan = false;
		ReadOutputCurve(Component, World, TEXT("CovCurve"), OutValue, bOutFound, bTaskRan);
		ASSERT_THAT(IsTrue(bTaskRan, TEXT("The system did not run in the game world")));
		Actor->Destroy();
	}

	// CovID: G1-020 - Node field bound to a removed variable falls back to the typed-in constant, with a compile warning, no crash
	TEST_METHOD(BrokenFieldBinding_RemovedVariable_FallsBackToConstant)
	{
		BuildBoundCurveSystem(true);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(BoundSystem)));
		float Value = 0.0f;
		bool bFound = false;
		RunBoundSystem(Value, bFound);
		ASSERT_THAT(IsTrue(bFound));
		ASSERT_THAT(IsNear(BoundValue, Value, UE_KINDA_SMALL_NUMBER, TEXT("Control: the bound value flows before the variable is removed")));

		TestRunner->AddExpectedMessagePlain(TEXT("Bound variable no longer exists"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		// Force-delete the variable out of the SV
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::RemoveEntry(Provider, UAFTestsUtilities::FindEntryByName(Provider, TEXT("CurveVar")), false, false)));
		Recompile(Provider);
		Recompile(BoundSystem);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithWarnings, CompileState(BoundSystem), TEXT("The broken binding must be surfaced as a compile warning, not silent")));

		RunBoundSystem(Value, bFound);
		ASSERT_THAT(IsTrue(bFound));
		ASSERT_THAT(IsNear(ConstantValue, Value, UE_KINDA_SMALL_NUMBER, TEXT("A binding to a removed variable must fall back to the typed-in constant")));
	}

	// CovID: G1-025 - Binding resolves only when the SV is imported: without import compile warning + constant, with import value flows
	// Consumer covered: System (Run Anim Node). State Tree / Anim Tree / Chooser / Layer Stack consumer variants are not built here.
	TEST_METHOD(FieldBinding_RequiresSharedVariablesImport)
	{
		// The compile warning for a binding whose provider is not imported is the behaviour under test
		TestRunner->AddExpectedMessagePlain(TEXT("Variable provider is not declared in this asset's Shared Variables dependencies"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		BuildBoundCurveSystem(false);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithWarnings, CompileState(BoundSystem), TEXT("Binding to a non-imported SV must warn")));
		float Value = 0.0f;
		bool bFound = false;
		RunBoundSystem(Value, bFound);
		ASSERT_THAT(IsTrue(bFound));
		ASSERT_THAT(IsNear(ConstantValue, Value, UE_KINDA_SMALL_NUMBER, TEXT("Without the import the field must use its constant")));

		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(BoundSystem, Provider)));
		Recompile(BoundSystem);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(BoundSystem)));
		RunBoundSystem(Value, bFound);
		ASSERT_THAT(IsTrue(bFound));
		ASSERT_THAT(IsNear(BoundValue, Value, UE_KINDA_SMALL_NUMBER, TEXT("With the import the bound value must flow")));
	}
};

} // namespace UE::UAF::Coverage::Variables

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
