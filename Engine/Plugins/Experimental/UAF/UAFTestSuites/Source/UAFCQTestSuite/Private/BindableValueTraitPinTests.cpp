// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "AnimNextFunctionReference.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraphFactory.h"
#include "Graph/RigUnit_AnimNextTraitStack.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMPin.h"
#include "UAFTestBlueprintLibrary.h"
#include "UAFTestBindableTraitData.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "BindingPropertyUtils.h"
#include "UncookedOnlyUtils.h"
#include "AssetToolsModule.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "PackageTools.h"
#include "UObject/ReferenceChainSearch.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"

// Exercises the FBindableBool public API (SetBinding, ClearBinding, Value mutation)
// and verifies the exported text changes are properly detected by the RigVM controller.
//
// A bindable trait pin unfolds into a ConstantValue sub-pin and a hidden Binding sub-pin,
// and its text is rebuilt from them. This test verifies both:
//  - Constant value and binding changes through the bindable pin's text
//  - The FBindableBool public API produces correctly differentiated export text,
//    which is the mechanism the RigVM controller uses for change detection
//
// Also hosts the UE-387884 regression tests: trait pin defaults holding a function binding
// stamped with the legacy variant Guid must be re-stamped to the identity Guid on load.
TEST_CLASS(FBindableValueTraitPinTests, "Animation.UAF.Functional")
{
	UUAFAnimGraph* AnimNextAnimationGraph = nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;
	URigVMController* Controller = nullptr;
	URigVMGraph* ControllerGraph = nullptr;
	const FString TraitStackNodeName = TEXT("AnimNextTraitStack");
	const FString TestTraitName = TEXT("FTestBindableTrait");
	const FString BoolPinName = GET_MEMBER_NAME_STRING_CHECKED(FUAFTestBindableTraitSharedData, bTestBool);

	// These tests create trait-based content.
	// a.UAF.AnimGraph.HideTraitNodes blocks trait-based content by default.
	TOptional<UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride> AllowTraitNodes;

	BEFORE_EACH()
	{
		AllowTraitNodes.Emplace(false);
		AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
	}

	AFTER_EACH()
	{
		// Cleanup for the save/reload test: drop the package and its file on disk
		if (!SavedPackageName.IsEmpty())
		{
			ReloadedPackage = nullptr;
			if (UPackage* LeftoverPackage = FindPackage(nullptr, *SavedPackageName))
			{
				UPackageTools::UnloadPackages({ LeftoverPackage });
			}
			if (!SavedPackageFileName.IsEmpty())
			{
				IFileManager::Get().Delete(*SavedPackageFileName);
			}
			SavedPackageName.Reset();
			SavedPackageFileName.Reset();
		}
		AllowTraitNodes.Reset();
	}

	// Verifies that setting and clearing a binding through the FBindableBool public API
	// (SetBinding, ClearBinding) changes the export text, which is how the RigVM controller
	// detects changes (RigVMController.cpp SetPinDefaultValue). Unbound and cleared are the
	// same state, so they export the same text. An empty binding still exports as Binding=None,
	// so importing cleared text also clears a stale binding.
	//
	// Uses ConstantValue=true (non-default) to match the LLT
	// BindableValueSerializationTests.
	TEST_METHOD(FBindableBool_PublicAPI_ExportTextDiffersPerState)
	{
		TestCommandBuilder
			.Do(TEXT("Verify export text differs for each FBindableBool state"), [&]()
			{
				const UScriptStruct* BoolStruct = FBindableBool::StaticStruct();
				ASSERT_THAT(IsNotNull(BoolStruct));

				FUAFPropertyBinding TestBinding;
				TestBinding.SourceType = EUAFBindingSourceType::Variable;

				// --- State 1: unbound (ConstantValue=true, no binding) ---
				FBindableBool Unbound(true);

				// --- State 2: bound (ConstantValue=true, binding set) ---
				FBindableBool Bound(true);
				Bound.SetBinding(TestBinding);
				ASSERT_THAT(IsTrue(Bound.HasBinding()));

				// --- State 3: cleared (ConstantValue=true, binding set then cleared) ---
				FBindableBool Cleared(true);
				Cleared.SetBinding(TestBinding);
				Cleared.ClearBinding();
				ASSERT_THAT(IsFalse(Cleared.HasBinding()));

				// Export each value against itself, as the editor and RigVM memory do, so every field is written.
				FString UnboundText, BoundText, ClearedText;
				BoolStruct->ExportText(UnboundText, &Unbound, &Unbound, nullptr, 0, nullptr, true);
				BoolStruct->ExportText(BoundText, &Bound, &Bound, nullptr, 0, nullptr, true);
				BoolStruct->ExportText(ClearedText, &Cleared, &Cleared, nullptr, 0, nullptr, true);

				// The RigVM controller compares pin text via string equality:
				//   if (InPin->GetDefaultValue() != ClampedDefaultValue)
				// Setting or clearing a binding must change the text so the controller detects it.

				// Setting a binding must produce different text from unbound
				ASSERT_THAT(IsTrue(UnboundText != BoundText));

				// Clearing a binding must produce different text from bound state
				ASSERT_THAT(IsTrue(ClearedText != BoundText));

				// Unbound and cleared are the same state and export the empty binding
				ASSERT_THAT(IsTrue(UnboundText == ClearedText));
				ASSERT_THAT(IsTrue(UnboundText.Contains(TEXT("Binding=None"))));

				// The bound text must contain the binding data
				ASSERT_THAT(IsTrue(BoundText.Contains(TEXT("Binding=/Script/UAF.UAFPropertyBinding("))));

				// The legacy __Binding field is only read, never written
				ASSERT_THAT(IsFalse(UnboundText.Contains(TEXT("__Binding"))));
				ASSERT_THAT(IsFalse(BoundText.Contains(TEXT("__Binding"))));
			});
	}

	// Verifies that FBindableBool on a trait pin round-trips constant value and
	// binding changes through the RigVM controller's SetPinDefaultValue /
	// GetDefaultValue, including undo and redo. The editor customization drives
	// this path via SetPerObjectValues on the bindable property handle.
	//
	// The Binding sub-pin must be hidden so it cannot be linked.
	// RigVM rebuilds the pin text from the sub-pins in its own member order, so values are checked by importing the text.
	TEST_METHOD(FBindableBool_RoundTripThroughController)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph Asset"), [&]()
			{
				CreateAnimNextAnimationGraph();
			})
			.Then(TEXT("Create a Trait Stack node"), [&]()
			{
				CreateTraitStackNode();
			})
			.Then(TEXT("Add test trait with FBindableBool"), [&]()
			{
				const FString SharedDataPath = FUAFTestBindableTraitSharedData::StaticStruct()->GetPathName();
				const FString Properties = FString::Printf(
					TEXT("(DecoratorSharedDataStruct=\"/Script/CoreUObject.ScriptStruct'%s'\",Name=\"%s\")"),
					*SharedDataPath, *TestTraitName);

				const FName TraitName = Controller->AddTrait(
					FName(*TraitStackNodeName),
					FName(TEXT("/Script/AnimNextAnimGraph.RigDecorator_AnimNextCppDecorator")),
					FName(*TestTraitName),
					Properties);
				ASSERT_THAT(IsTrue(TraitName.ToString().Equals(TestTraitName)));
			})
			.Then(TEXT("Verify bTestBool pin has a ConstantValue sub-pin and a hidden Binding sub-pin"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));
				ASSERT_THAT(AreEqual(2, BoolPin->GetSubPins().Num()));

				const URigVMPin* ConstantValuePin = BoolPin->FindSubPin(TEXT("ConstantValue"));
				ASSERT_THAT(IsNotNull(ConstantValuePin));
				ASSERT_THAT(IsTrue(ConstantValuePin->GetDirection() != ERigVMPinDirection::Hidden));

				const URigVMPin* BindingPin = BoolPin->FindSubPin(TEXT("Binding"));
				ASSERT_THAT(IsNotNull(BindingPin));
				ASSERT_THAT(IsTrue(BindingPin->GetDirection() == ERigVMPinDirection::Hidden));
			})
			.Then(TEXT("Verify the initial default is an unbound false constant"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsFalse(Value.GetConstantValue()));
				ASSERT_THAT(IsFalse(Value.HasBinding()));
			})
			.Then(TEXT("Change only the constant through the pin text"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				const FBindableBool Changed(true);
				FString ChangedText;
				FBindableBool::StaticStruct()->ExportText(ChangedText, &Changed, &Changed, nullptr, PPF_None, nullptr, true);
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), ChangedText)));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsTrue(Value.GetConstantValue()));
				ASSERT_THAT(IsFalse(Value.HasBinding()));
			})
			.Then(TEXT("Set a binding through the pin text"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				FBindableBool Bound(true);
				Bound.SetBinding(Binding);
				FString BoundText;
				FBindableBool::StaticStruct()->ExportText(BoundText, &Bound, &Bound, nullptr, PPF_None, nullptr, true);

				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), BoundText)));
				BoundPinText = BoolPin->GetDefaultValue();

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsTrue(Value.GetConstantValue()));
				ASSERT_THAT(IsTrue(Value.HasBinding()));
			})
			.Then(TEXT("Clear the binding through the pin text"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				FBindableBool Cleared(true);
				FString ClearedText;
				FBindableBool::StaticStruct()->ExportText(ClearedText, &Cleared, &Cleared, nullptr, PPF_None, nullptr, true);

				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), ClearedText)));
				ClearedPinText = BoolPin->GetDefaultValue();
				ASSERT_THAT(IsTrue(ClearedPinText != BoundPinText));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsTrue(Value.GetConstantValue()));
				ASSERT_THAT(IsFalse(Value.HasBinding()));
			})
			.Then(TEXT("Undo restores the binding and redo clears it again"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				ASSERT_THAT(IsTrue(Controller->Undo()));
				ASSERT_THAT(IsTrue(BoolPin->GetDefaultValue() == BoundPinText));

				ASSERT_THAT(IsTrue(Controller->Redo()));
				ASSERT_THAT(IsTrue(BoolPin->GetDefaultValue() == ClearedPinText));
			})
			.Then(TEXT("Legacy pin text with a __Binding field still imports"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				const FString LegacyText = TEXT("(ConstantValue=False,__Binding=(SourceType=Variable,SourceVariable=(Name=\"LegacyVar\")))");
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), LegacyText)));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsFalse(Value.GetConstantValue()));
				ASSERT_THAT(IsNotNull(Value.GetBinding()));
				ASSERT_THAT(IsTrue(Value.GetBinding()->SourceVariable.GetName() == FName(TEXT("LegacyVar"))));
			});
	}

	// Verifies that clearing a binding from the trait stack details panel reaches the pin.
	// The details panel writes the pin with BindingPropertyUtils::ExportPinDefaultText.
	// An export against a default instance would leave out the empty binding, and the pin would keep the old one.
	TEST_METHOD(FBindableBool_ClearBindingWithDetailsPanelText)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph Asset"), [&]()
			{
				CreateAnimNextAnimationGraph();
			})
			.Then(TEXT("Create a Trait Stack node"), [&]()
			{
				CreateTraitStackNode();
			})
			.Then(TEXT("Add test trait"), [&]()
			{
				AddTestTrait();
			})
			.Then(TEXT("Set a binding through the pin text"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				FBindableBool Bound(true);
				Bound.SetBinding(Binding);
				FString BoundText;
				FBindableBool::StaticStruct()->ExportText(BoundText, &Bound, &Bound, nullptr, PPF_None, nullptr, true);
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), BoundText)));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsTrue(Value.HasBinding()));
			})
			.Then(TEXT("Clear the binding with the text the details panel writes"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				const FProperty* BoolProperty = FUAFTestBindableTraitSharedData::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFTestBindableTraitSharedData, bTestBool));
				ASSERT_THAT(IsNotNull(BoolProperty));

				const FBindableBool Cleared(true);
				const FString ClearedText = UE::UAF::UncookedOnly::BindingPropertyUtils::ExportPinDefaultText(BoolProperty, reinterpret_cast<const uint8*>(&Cleared));
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), ClearedText)));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsTrue(Value.GetConstantValue()));
				ASSERT_THAT(IsFalse(Value.HasBinding()));
			});
	}

	// Verifies that FBindableBool binding state round-trips through text
	// export/import. Exercises SetBinding/ClearBinding with UScriptStruct
	// ExportText/ImportText -- the same serialization path the RigVM uses
	// for pin default values and the editor customization triggers via
	// SetPerObjectValues.
	//
	// This test proves that:
	//  - Binding data survives ExportText -> ImportText round-trip
	//  - HasBinding() and GetBinding() return the correct state after import
	//  - Setting a binding changes the export text
	TEST_METHOD(FBindableBool_BindingTextSerializationRoundTrip)
	{
		TestCommandBuilder
			.Do(TEXT("Export, import, and verify binding round-trip for each state"), [&]()
			{
				const UScriptStruct* BoolStruct = FBindableBool::StaticStruct();
				ASSERT_THAT(IsNotNull(BoolStruct));

				FUAFPropertyBinding TestBinding;
				TestBinding.SourceType = EUAFBindingSourceType::Variable;

				// --- State 1: bound (ConstantValue=true, binding set) ---
				FBindableBool Bound(true);
				Bound.SetBinding(TestBinding);

				FString BoundText;
				BoolStruct->ExportText(BoundText, &Bound, &Bound, nullptr, 0, nullptr, true);
				ASSERT_THAT(IsTrue(BoundText.Contains(TEXT("Binding=/Script/UAF.UAFPropertyBinding("))));

				// Import bound text into a fresh instance via UScriptStruct::ImportText
				// (dispatches to native ImportTextItem for STRUCT_ImportTextItemNative)
				FBindableBool ImportedBound;
				ASSERT_THAT(IsNotNull(BoolStruct->ImportText(*BoundText, &ImportedBound, nullptr, 0, nullptr, BoolStruct->GetName())));
				ASSERT_THAT(IsTrue(ImportedBound.HasBinding()));
				ASSERT_THAT(IsTrue(ImportedBound.GetConstantValue() == true));

				// Verify the imported binding matches the original
				const FUAFPropertyBinding* ImportedBinding = ImportedBound.GetBinding();
				ASSERT_THAT(IsNotNull(ImportedBinding));
				ASSERT_THAT(IsTrue(ImportedBinding->SourceType == EUAFBindingSourceType::Variable));

				// --- State 2: cleared (ConstantValue=true, binding cleared) ---
				FBindableBool Cleared(true);
				Cleared.SetBinding(TestBinding);
				Cleared.ClearBinding();

				FString ClearedText;
				BoolStruct->ExportText(ClearedText, &Cleared, &Cleared, nullptr, 0, nullptr, true);
				ASSERT_THAT(IsTrue(ClearedText.Contains(TEXT("Binding=None"))));

				// Import cleared text
				FBindableBool ImportedCleared;
				ASSERT_THAT(IsNotNull(BoolStruct->ImportText(*ClearedText, &ImportedCleared, nullptr, 0, nullptr, BoolStruct->GetName())));
				ASSERT_THAT(IsFalse(ImportedCleared.HasBinding()));
				ASSERT_THAT(IsTrue(ImportedCleared.GetConstantValue() == true));

				// --- State 3: unbound (ConstantValue=true, never had binding) ---
				FBindableBool Unbound(true);
				FString UnboundText;
				BoolStruct->ExportText(UnboundText, &Unbound, &Unbound, nullptr, 0, nullptr, true);

				// Setting or clearing a binding must change the export text so that
				// the RigVM controller's text comparison detects it
				ASSERT_THAT(IsTrue(BoundText != UnboundText));
				ASSERT_THAT(IsTrue(BoundText != ClearedText));
			});
	}

	// Regression coverage for UE-387884: a trait pin default holding a function binding stamped
	// with the legacy variant Guid is rewritten to the identity Guid by the load-time fixup.
	TEST_METHOD(FBindableBool_StaleVariantGuidInPinDefault_ReStampedByLoadFixup)
	{
		TestCommandBuilder
			.Do(TEXT("Create an asset with a public parameterless function"), [&]()
			{
				FunctionAsset = CastChecked<UUAFSystem>(
					UAFTestsUtilities::CreateFactoryObject(
						NewObject<UUAFSystemFactory>(GetTransientPackage()),
						UUAFSystem::StaticClass()));
				ASSERT_THAT(IsNotNull(FunctionAsset));

				URigVMLibraryNode* FuncNode = UAFTestsUtilities::AddFunctionNode(FunctionAsset, TEXT("GetBool"));
				UAFTestsUtilities::AddPin(FunctionAsset, FuncNode, ERigVMPinDirection::Output,
					TEXT("ReturnValue"), TEXT("bool"), NAME_None, TEXT("true"));
				UUAFTestBlueprintLibrary::MarkFunctionAsPublic(FunctionAsset, TEXT("GetBool"));
				UUAFRigVMAssetLibrary::RecompileVM(FunctionAsset);

				const FAnimNextFunctionReference NameReference = FAnimNextFunctionReference::FromEventName(
					UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(TEXT("GetBool")), FunctionAsset);
				FunctionHeader = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(NameReference);
				ASSERT_THAT(IsTrue(FunctionHeader.IsValid()));
				ASSERT_THAT(IsTrue(FunctionHeader.Variant.Guid.IsValid()));
				ASSERT_THAT(IsTrue(FunctionHeader.Variant.Guid != FunctionHeader.LibraryPointer.GetGuid()));
			})
			.Then(TEXT("Create AnimNext Animation Graph Asset"), [&]()
			{
				CreateAnimNextAnimationGraph();
			})
			.Then(TEXT("Create a Trait Stack node"), [&]()
			{
				CreateTraitStackNode();
			})
			.Then(TEXT("Add test trait with FBindableBool"), [&]()
			{
				const FString SharedDataPath = FUAFTestBindableTraitSharedData::StaticStruct()->GetPathName();
				const FString Properties = FString::Printf(
					TEXT("(DecoratorSharedDataStruct=\"/Script/CoreUObject.ScriptStruct'%s'\",Name=\"%s\")"),
					*SharedDataPath, *TestTraitName);

				const FName TraitName = Controller->AddTrait(
					FName(*TraitStackNodeName),
					FName(TEXT("/Script/AnimNextAnimGraph.RigDecorator_AnimNextCppDecorator")),
					FName(*TestTraitName),
					Properties);
				ASSERT_THAT(IsTrue(TraitName.ToString().Equals(TestTraitName)));
			})
			.Then(TEXT("Write a stale variant-Guid function binding into the pin default"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				// Recreate what FromHeader produced before the fix: a reference carrying the variant Guid
				FRigVMGraphFunctionHeader StaleHeader = FunctionHeader;
				StaleHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FunctionHeader.Variant.Guid);

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(StaleHeader, FunctionAsset));

				FBindableBool Bound(true);
				Bound.SetBinding(MoveTemp(Binding));

				FString BoundText;
				FBindableBool::StaticStruct()->ExportText(BoundText, &Bound, nullptr, nullptr, 0, nullptr, true);
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), BoundText)));
				ASSERT_THAT(IsTrue(BoolPin->GetDefaultValue().Contains(FunctionHeader.Variant.Guid.ToString())));
			})
			.Then(TEXT("Run the load fixup and verify the pin default holds the identity Guid"), [&]()
			{
				UUAFTestBlueprintLibrary::ReStampStaleFunctionReferencesOnLoad(AnimNextAnimationGraph);

				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				const FString FixedText = BoolPin->GetDefaultValue();
				ASSERT_THAT(IsTrue(FixedText.Contains(FunctionHeader.LibraryPointer.GetGuid().ToString())));
				ASSERT_THAT(IsFalse(FixedText.Contains(FunctionHeader.Variant.Guid.ToString())));
			});
	}

	// A trait pin default saved with the legacy __Binding text field is rewritten in the current format
	// by the load-time fixup, keeping both the constant value and the binding.
	TEST_METHOD(FBindableBool_LegacyBindingTextInPinDefault_RewrittenByLoadFixup)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph Asset"), [&]()
			{
				CreateAnimNextAnimationGraph();
			})
			.Then(TEXT("Create a Trait Stack node"), [&]()
			{
				CreateTraitStackNode();
			})
			.Then(TEXT("Add test trait with FBindableBool"), [&]()
			{
				const FString SharedDataPath = FUAFTestBindableTraitSharedData::StaticStruct()->GetPathName();
				const FString Properties = FString::Printf(
					TEXT("(DecoratorSharedDataStruct=\"/Script/CoreUObject.ScriptStruct'%s'\",Name=\"%s\")"),
					*SharedDataPath, *TestTraitName);

				const FName TraitName = Controller->AddTrait(
					FName(*TraitStackNodeName),
					FName(TEXT("/Script/AnimNextAnimGraph.RigDecorator_AnimNextCppDecorator")),
					FName(*TestTraitName),
					Properties);
				ASSERT_THAT(IsTrue(TraitName.ToString().Equals(TestTraitName)));
			})
			.Then(TEXT("Write legacy binding text into the pin default"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				const FString LegacyText = TEXT("(ConstantValue=True,__Binding=(SourceType=Variable,SourceVariable=(Name=\"LegacyVar\")))");
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), LegacyText)));

				// __Binding has no sub-pin, so RigVM keeps it in the pin's own text until the fixup clears it
				ASSERT_THAT(IsTrue(BoolPin->GetDefaultValue().Contains(TEXT("__Binding"))));
			})
			.Then(TEXT("Run the load fixup and verify the pin default holds the current format"), [&]()
			{
				UUAFTestBlueprintLibrary::UpgradeLegacyBindableTextOnLoad(AnimNextAnimationGraph);

				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				const FString FixedText = BoolPin->GetDefaultValue();
				ASSERT_THAT(IsFalse(FixedText.Contains(TEXT("__Binding"))));
				ASSERT_THAT(IsTrue(FixedText.Contains(TEXT("Binding=/Script/UAF.UAFPropertyBinding("))));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsTrue(Value.GetConstantValue()));
				ASSERT_THAT(IsNotNull(Value.GetBinding()));
				ASSERT_THAT(IsTrue(Value.GetBinding()->SourceVariable.GetName() == FName("LegacyVar")));
			});
	}

	// A trait pin default saved before a binding's function source became an FUAFFunctionCall still loads its function.
	TEST_METHOD(FBindableBool_OldFunctionReferenceTextInPinDefault_LoadsFunction)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph Asset"), [&]()
			{
				CreateAnimNextAnimationGraph();
			})
			.Then(TEXT("Create a Trait Stack node"), [&]()
			{
				CreateTraitStackNode();
			})
			.Then(TEXT("Add test trait"), [&]()
			{
				AddTestTrait();
			})
			.Then(TEXT("Write a binding with an old function reference into the pin default and read it back"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				FRigVMGraphFunctionHeader Header;
				Header.Name = TEXT("OldFunction");
				Header.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid::NewGuid());
				const FAnimNextFunctionReference Reference = FAnimNextFunctionReference::FromHeader(Header, nullptr);

				FString ReferenceText;
				FAnimNextFunctionReference::StaticStruct()->ExportText(ReferenceText, &Reference, nullptr, nullptr, PPF_None, nullptr);
				const FString OldText = FString::Printf(TEXT("(ConstantValue=True,Binding=%s(SourceFunction=%s,SourceType=Function))"),
					*FUAFPropertyBinding::StaticStruct()->GetPathName(), *ReferenceText);
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), OldText)));

				FBindableBool Value;
				ASSERT_THAT(IsTrue(ImportPinValue(BoolPin, Value)));
				ASSERT_THAT(IsTrue(Value.GetConstantValue()));
				ASSERT_THAT(IsNotNull(Value.GetBinding()));
				ASSERT_THAT(IsTrue(Value.GetBinding()->SourceType == EUAFBindingSourceType::Function));
				ASSERT_THAT(IsTrue(Value.GetBinding()->FunctionCall.GetFunction() == Reference));
			});
	}

	// The load-time fixup walks into array elements and nested struct pins to find bindables.
	// Each bindable there has sub-pins, so the fixup must also clear the legacy text from the bindable pin's own text.
	TEST_METHOD(FBindableFloat_LegacyBindingTextInArrayAndNestedPins_RewrittenByLoadFixup)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph Asset"), [&]()
			{
				CreateAnimNextAnimationGraph();
			})
			.Then(TEXT("Create a Trait Stack node"), [&]()
			{
				CreateTraitStackNode();
			})
			.Then(TEXT("Add test trait"), [&]()
			{
				AddTestTrait();
			})
			.Then(TEXT("Write legacy binding text into an array element and a nested bindable"), [&]()
			{
				const FString LegacyText = TEXT("(ConstantValue=1.500000,__Binding=(SourceType=Variable,SourceVariable=(Name=\"LegacyVar\")))");

				URigVMPin* ArrayPin = FindTestTraitPin(TEXT("TestFloatArray"));
				ASSERT_THAT(IsNotNull(ArrayPin));
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(ArrayPin->GetPinPath(), FString::Printf(TEXT("(%s)"), *LegacyText))));

				URigVMPin* NestedPin = FindTestTraitPin(TEXT("TestNested.Inner"));
				ASSERT_THAT(IsNotNull(NestedPin));
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(NestedPin->GetPinPath(), LegacyText)));

				URigVMPin* ElementPin = FindTestTraitPin(TEXT("TestFloatArray.0"));
				ASSERT_THAT(IsNotNull(ElementPin));
				ASSERT_THAT(IsTrue(ElementPin->GetDefaultValue().Contains(TEXT("__Binding"))));
				ASSERT_THAT(IsTrue(NestedPin->GetDefaultValue().Contains(TEXT("__Binding"))));
			})
			.Then(TEXT("Run the load fixup and verify both pins hold the current format"), [&]()
			{
				UUAFTestBlueprintLibrary::UpgradeLegacyBindableTextOnLoad(AnimNextAnimationGraph);

				for (const TCHAR* PinPath : { TEXT("TestFloatArray.0"), TEXT("TestNested.Inner") })
				{
					URigVMPin* Pin = FindTestTraitPin(PinPath);
					ASSERT_THAT(IsNotNull(Pin));
					ASSERT_THAT(IsFalse(Pin->GetDefaultValue().Contains(TEXT("__Binding"))));

					FBindableFloat Value;
					ASSERT_THAT(IsTrue(ImportPinValue(Pin, Value)));
					ASSERT_THAT(IsTrue(Value.GetConstantValue() == 1.5f));
					ASSERT_THAT(IsNotNull(Value.GetBinding()));
					ASSERT_THAT(IsTrue(Value.GetBinding()->SourceVariable.GetName() == FName("LegacyVar")));
				}
			});
	}

	// Regression coverage for UE-387884 through the real load path: saves a graph whose pin default
	// holds a variant-Guid reference, unloads it, reloads it from disk, and verifies HandlePackageDone
	// re-stamped the pin default to the identity Guid without any direct fixup call.
	TEST_METHOD(FBindableBool_StaleVariantGuidInPinDefault_ReStampedOnPackageReload)
	{
		TestCommandBuilder
			.Do(TEXT("Create a savable anim graph asset hosting a public function"), [&]()
			{
				// Editors left open by earlier tests hold references that would defeat the purge below
				AssetEditorSubsystem->CloseAllAssetEditors();

				// /Temp packages are memory-only for the package loader, so create the asset under
				// /Game where a genuine load-from-disk round trip is supported.
				IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
				FString UniquePackageName;
				FString UniqueAssetName;
				AssetTools.CreateUniqueAssetName(TEXT("/Game/UE387884StaleGuidGraph"), TEXT(""), UniquePackageName, UniqueAssetName);

				UPackage* Package = CreatePackage(*UniquePackageName);
				ASSERT_THAT(IsNotNull(Package));

				UFactory* Factory = NewObject<UUAFAnimGraphFactory>(GetTransientPackage());
				AnimNextAnimationGraph = CastChecked<UUAFAnimGraph>(Factory->FactoryCreateNew(
					UUAFAnimGraph::StaticClass(), Package, FName(*UniqueAssetName), RF_Public | RF_Standalone, nullptr, GWarn));
				ASSERT_THAT(IsNotNull(AnimNextAnimationGraph));

				URigVMLibraryNode* FuncNode = UAFTestsUtilities::AddFunctionNode(AnimNextAnimationGraph, TEXT("GetBool"));
				ASSERT_THAT(IsNotNull(FuncNode));
				UAFTestsUtilities::AddPin(AnimNextAnimationGraph, FuncNode, ERigVMPinDirection::Output,
					TEXT("ReturnValue"), TEXT("bool"), NAME_None, TEXT("true"));
				UUAFTestBlueprintLibrary::MarkFunctionAsPublic(AnimNextAnimationGraph, TEXT("GetBool"));
				UUAFRigVMAssetLibrary::RecompileVM(AnimNextAnimationGraph);

				const FAnimNextFunctionReference NameReference = FAnimNextFunctionReference::FromEventName(
					UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(TEXT("GetBool")), AnimNextAnimationGraph);
				FunctionHeader = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(NameReference);
				ASSERT_THAT(IsTrue(FunctionHeader.IsValid()));
				ASSERT_THAT(IsTrue(FunctionHeader.Variant.Guid.IsValid()));
				ASSERT_THAT(IsTrue(FunctionHeader.Variant.Guid != FunctionHeader.LibraryPointer.GetGuid()));
			})
			.Then(TEXT("Create a Trait Stack node"), [&]()
			{
				CreateTraitStackNode();
			})
			.Then(TEXT("Add test trait with FBindableBool"), [&]()
			{
				const FString SharedDataPath = FUAFTestBindableTraitSharedData::StaticStruct()->GetPathName();
				const FString Properties = FString::Printf(
					TEXT("(DecoratorSharedDataStruct=\"/Script/CoreUObject.ScriptStruct'%s'\",Name=\"%s\")"),
					*SharedDataPath, *TestTraitName);

				const FName TraitName = Controller->AddTrait(
					FName(*TraitStackNodeName),
					FName(TEXT("/Script/AnimNextAnimGraph.RigDecorator_AnimNextCppDecorator")),
					FName(*TestTraitName),
					Properties);
				ASSERT_THAT(IsTrue(TraitName.ToString().Equals(TestTraitName)));
			})
			.Then(TEXT("Write a stale variant-Guid function binding into the pin default"), [&]()
			{
				URigVMPin* BoolPin = FindTestTraitBoolPin();
				ASSERT_THAT(IsNotNull(BoolPin));

				// Recreate what FromHeader produced before the fix: a reference carrying the variant Guid.
				// The function lives on this same asset so the reference survives the package round-trip.
				FRigVMGraphFunctionHeader StaleHeader = FunctionHeader;
				StaleHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FunctionHeader.Variant.Guid);

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(StaleHeader, AnimNextAnimationGraph));

				FBindableBool Bound(true);
				Bound.SetBinding(MoveTemp(Binding));

				FString BoundText;
				FBindableBool::StaticStruct()->ExportText(BoundText, &Bound, nullptr, nullptr, 0, nullptr, true);
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(BoolPin->GetPinPath(), BoundText)));
				ASSERT_THAT(IsTrue(BoolPin->GetDefaultValue().Contains(FunctionHeader.Variant.Guid.ToString())));
			})
			.Then(TEXT("Save the package and purge it from memory"), [&]()
			{
				UPackage* Package = AnimNextAnimationGraph->GetPackage();
				ASSERT_THAT(IsNotNull(Package));
				SavedPackageName = Package->GetName();
				SavedAssetName = AnimNextAnimationGraph->GetName();
				SavedPackageFileName = FPackageName::LongPackageNameToFilename(SavedPackageName, FPackageName::GetAssetPackageExtension());

				Package->MarkAsFullyLoaded();
				FSavePackageArgs SaveArgs;
				SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
				SaveArgs.Error = GWarn;
				ASSERT_THAT(IsTrue(UPackage::SavePackage(Package, AnimNextAnimationGraph, *SavedPackageFileName, SaveArgs)));
				ASSERT_THAT(IsTrue(FPackageName::DoesPackageExist(SavedPackageName)));

				// Purge the package so the reload below deserializes from disk (same pattern as the
				// engine's FLoadingTestsScope): drop standalone flags, our references, then collect.
				ForEachObjectWithPackage(Package, [](UObject* InObject)
				{
					InObject->ClearFlags(RF_Standalone);
					return true;
				});
				Package->ClearFlags(RF_Standalone);
				AnimNextAnimationGraph = nullptr;
				Controller = nullptr;
				ControllerGraph = nullptr;

				// The graph edits above recorded undo transactions that hold hard references
				GEditor->ResetTransaction(FText::FromString(TEXT("UE387884 reload test")));

				CollectGarbage(RF_NoFlags);

				UPackage* LeftoverPackage = FindPackage(nullptr, *SavedPackageName);
				if (LeftoverPackage != nullptr)
				{
					FReferenceChainSearch::FindAndPrintStaleReferencesToObject(LeftoverPackage, EPrintStaleReferencesOptions::Display);
				}
				ASSERT_THAT(IsTrue(LeftoverPackage == nullptr));
			})
			.Then(TEXT("Reload from disk"), [&]()
			{
				ReloadedPackage = LoadPackage(nullptr, *SavedPackageName, LOAD_None);
				ASSERT_THAT(IsNotNull(ReloadedPackage));
			})
			// LoadPackage can return before deferred completion, so wait for the asset to be fully
			// loaded before inspecting it.
			.Until(TEXT("Wait for the reloaded asset to finish loading"), [&]()
			{
				const UUAFAnimGraph* ReloadedGraph = FindReloadedGraph();
				return ReloadedGraph != nullptr && !ReloadedGraph->HasAnyFlags(RF_NeedLoad | RF_NeedPostLoad);
			})
			.Then(TEXT("Verify the load path re-stamped the pin default"), [&]()
			{
				UUAFAnimGraph* ReloadedGraph = FindReloadedGraph();
				ASSERT_THAT(IsNotNull(ReloadedGraph));

				URigVMNode* StackNode = nullptr;
				for (URigVMGraph* Model : UUAFRigVMAssetLibrary::GetAllModels(ReloadedGraph))
				{
					StackNode = Model->FindNodeByName(FName(*TraitStackNodeName));
					if (StackNode != nullptr)
					{
						break;
					}
				}
				if (StackNode == nullptr)
				{
					ASSERT_FAIL("Trait stack node not found in the reloaded graph");
				}

				const FString BoolPinPath = FString::Printf(TEXT("%s.%s"), *TestTraitName, *BoolPinName);
				URigVMPin* BoolPin = StackNode->FindPin(BoolPinPath);
				ASSERT_THAT(IsNotNull(BoolPin));

				const FString FixedText = BoolPin->GetDefaultValue();
				ASSERT_THAT(IsTrue(FixedText.Contains(FunctionHeader.LibraryPointer.GetGuid().ToString())));
				ASSERT_THAT(IsFalse(FixedText.Contains(FunctionHeader.Variant.Guid.ToString())));
			});
	}

protected:
	UUAFSystem* FunctionAsset = nullptr;
	FRigVMGraphFunctionHeader FunctionHeader;
	FString BoundPinText;
	FString ClearedPinText;
	FString SavedPackageName;
	FString SavedAssetName;
	FString SavedPackageFileName;
	UPackage* ReloadedPackage = nullptr;

	// Freshly loading objects can be hidden from FindObject until deferred completion runs, so
	// locate the reloaded asset through its package association instead.
	UUAFAnimGraph* FindReloadedGraph()
	{
		if (ReloadedPackage == nullptr)
		{
			return nullptr;
		}
		UUAFAnimGraph* FoundGraph = nullptr;
		ForEachObjectWithPackage(ReloadedPackage, [&FoundGraph](UObject* InObject)
		{
			FoundGraph = Cast<UUAFAnimGraph>(InObject);
			return FoundGraph == nullptr;
		});
		return FoundGraph;
	}

	// InPinPath is relative to the test trait, for example "TestNested.Inner".
	URigVMPin* FindTestTraitPin(const FString& InPinPath)
	{
		URigVMNode* StackNode = ControllerGraph->FindNodeByName(FName(*TraitStackNodeName));
		if (StackNode == nullptr)
		{
			return nullptr;
		}
		return StackNode->FindPin(FString::Printf(TEXT("%s.%s"), *TestTraitName, *InPinPath));
	}

	URigVMPin* FindTestTraitBoolPin()
	{
		return FindTestTraitPin(BoolPinName);
	}

	template<typename BindableType>
	static bool ImportPinValue(const URigVMPin* InPin, BindableType& OutValue)
	{
		const UScriptStruct* BindableStruct = BindableType::StaticStruct();
		return BindableStruct->ImportText(*InPin->GetDefaultValue(), &OutValue, nullptr, PPF_None, nullptr, BindableStruct->GetName()) != nullptr;
	}

	void AddTestTrait()
	{
		const FString SharedDataPath = FUAFTestBindableTraitSharedData::StaticStruct()->GetPathName();
		const FString Properties = FString::Printf(
			TEXT("(DecoratorSharedDataStruct=\"/Script/CoreUObject.ScriptStruct'%s'\",Name=\"%s\")"),
			*SharedDataPath, *TestTraitName);

		const FName TraitName = Controller->AddTrait(
			FName(*TraitStackNodeName),
			FName(TEXT("/Script/AnimNextAnimGraph.RigDecorator_AnimNextCppDecorator")),
			FName(*TestTraitName),
			Properties);
		ASSERT_THAT(IsTrue(TraitName.ToString().Equals(TestTraitName)));
	}

	void CreateAnimNextAnimationGraph()
	{
		const TSubclassOf<UUAFAnimGraphFactory> AnimGraphFactoryClass = UUAFAnimGraphFactory::StaticClass();
		UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFAnimGraphFactory>(GetTransientPackage(), AnimGraphFactoryClass.Get()), UUAFAnimGraph::StaticClass(), "TestBindableTraitPinGraph");
		AnimNextAnimationGraph = CastChecked<UUAFAnimGraph>(FactoryObject);
		ASSERT_THAT(IsNotNull(AnimNextAnimationGraph));
		ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(AnimNextAnimationGraph)));
	}

	void CreateTraitStackNode()
	{
		Controller = UUAFRigVMAssetLibrary::GetControllerByName(AnimNextAnimationGraph, TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(Controller));

		ControllerGraph = Controller->GetGraph();
		ASSERT_THAT(IsNotNull(ControllerGraph));

		TestRunner->AddExpectedError(TEXT("Base Trait Data is Invalid. Please, select a new Base Trait."), EAutomationExpectedErrorFlags::Contains, -1);

		URigVMUnitNode* TraitStackNode = Controller->AddUnitNodeFromStructPath(
			FRigUnit_AnimNextTraitStack::StaticStruct()->GetPathName(),
			TEXT("Execute"),
			FVector2D::ZeroVector,
			TEXT("AnimNextTraitStack"));
		ASSERT_THAT(IsNotNull(TraitStackNode));
		ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(*TraitStackNodeName))));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
