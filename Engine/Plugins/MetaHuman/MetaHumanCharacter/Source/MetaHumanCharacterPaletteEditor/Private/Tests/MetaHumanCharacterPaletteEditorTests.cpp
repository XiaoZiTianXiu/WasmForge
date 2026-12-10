// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "MetaHumanCharacterEditorPipelineSpecification.h"
#include "MetaHumanCharacterPipelineSpecification.h"
#include "MetaHumanCollection.h"
#include "MetaHumanInstance.h"
#include "MetaHumanCollectionBlueprintLibrary.h"
#include "MetaHumanCharacterPalette.h"
#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanCollectionEditingSubsystem.h"
#include "MetaHumanCollectionEditingSession.h"
#include "MetaHumanCollectionSessionHandle.h"
#include "MetaHumanEditingSessionBase.h"
#include "MetaHumanInstanceEditingSession.h"
#include "MetaHumanInstanceSessionHandle.h"
#include "MetaHumanCollectionFactory.h"
#include "ReplaceItemDialog.h"
#include "PaletteEditor/MetaHumanCharacterPaletteAssetEditor.h"
#include "PaletteEditor/MetaHumanCharacterPaletteEditorCommands.h"
#include "PaletteEditor/MetaHumanCharacterPaletteEditorToolkit.h"
#include "Widgets/SCollectionItemTileView.h"
#include "IPythonScriptPlugin.h"
#include "PythonScriptTypes.h"
#include "MetaHumanCollectionEditorPipeline.h"
#include "MetaHumanWardrobeItem.h"
#include "Tests/MetaHumanCharacterTestEditorPipeline.h"
#include "Tests/MetaHumanCharacterTestPipeline.h"

#include "AssetRegistry/AssetData.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "PackageTools.h"
#include "ISinglePropertyView.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

/**
 * Base for tests that can't run without Python.
 *
 * PythonScriptPlugin is an optional dependency of this plugin, so these tests are skipped, rather
 * than failed, when it isn't loaded.
 */
class FMetaHumanPythonAutomationTestBase : public FAutomationTestBase
{
public:
	FMetaHumanPythonAutomationTestBase(const FString& InName, const bool bInComplexTask)
		: FAutomationTestBase(InName, bInComplexTask)
	{
	}

protected:
	virtual bool CanRunInEnvironment(const FString& TestParams, FString* OutReason, bool* OutWarn) const override
	{
		const IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
		if (Python && Python->IsPythonAvailable())
		{
			return true;
		}

		if (OutReason)
		{
			*OutReason = TEXT("Requires the optional PythonScriptPlugin, which isn't available");
		}
		if (OutWarn)
		{
			*OutWarn = false;
		}
		return false;
	}
};

struct FNameLexicalNotLess
{
	bool operator()(const FName& A, const FName& B) const
	{
		return A.Compare(B) >= 0;
	}
};

namespace
{
using EDetailsPanel = FMetaHumanCharacterPaletteEditorToolkit::EDetailsPanelForTesting;

/** Edits a property through the real Details row, as a user would. */
template<typename ValueType>
bool SetDetailsPropertyValue(const FMetaHumanCharacterPaletteEditorToolkit* Toolkit, EDetailsPanel Panel, FName PropertyName, const ValueType& Value, const UStruct* OwnerStruct = nullptr)
{
	const TSharedPtr<IPropertyHandle> Property = Toolkit->FindDetailsPropertyHandleForTesting(Panel, PropertyName, OwnerStruct);
	return Property.IsValid() && Property->SetValue(Value) == FPropertyAccess::Success;
}

/** Reads the value the Details row is currently showing. */
template<typename ValueType>
ValueType GetDetailsPropertyValue(const FMetaHumanCharacterPaletteEditorToolkit* Toolkit, EDetailsPanel Panel, FName PropertyName, const UStruct* OwnerStruct = nullptr)
{
	ValueType Value{};
	const TSharedPtr<IPropertyHandle> Property = Toolkit->FindDetailsPropertyHandleForTesting(Panel, PropertyName, OwnerStruct);
	if (Property.IsValid())
	{
		Property->GetValue(Value);
	}
	return Value;
}

bool IsApplyCommandEnabled(const FMetaHumanCharacterPaletteEditorToolkit* Toolkit)
{
	return Toolkit->GetToolkitCommands()->CanExecuteAction(FMetaHumanCharacterPaletteEditorCommands::Get().Apply.ToSharedRef());
}

bool EditSelectedItemDisplayName(const FMetaHumanCharacterPaletteEditorToolkit* Toolkit, const FText& DisplayName)
{
	return SetDetailsPropertyValue(Toolkit, EDetailsPanel::Item, GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterPaletteItem, DisplayName), DisplayName, FMetaHumanCharacterPaletteItem::StaticStruct());
}

bool EditSelectedItemVariation(const FMetaHumanCharacterPaletteEditorToolkit* Toolkit, FName Variation)
{
	return SetDetailsPropertyValue(Toolkit, EDetailsPanel::Item, GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterPaletteItem, Variation), Variation, FMetaHumanCharacterPaletteItem::StaticStruct());
}

FText GetSelectedItemDisplayName(const FMetaHumanCharacterPaletteEditorToolkit* Toolkit)
{
	return GetDetailsPropertyValue<FText>(Toolkit, EDetailsPanel::Item, GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterPaletteItem, DisplayName), FMetaHumanCharacterPaletteItem::StaticStruct());
}

FName GetSelectedItemVariation(const FMetaHumanCharacterPaletteEditorToolkit* Toolkit)
{
	return GetDetailsPropertyValue<FName>(Toolkit, EDetailsPanel::Item, GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterPaletteItem, Variation), FMetaHumanCharacterPaletteItem::StaticStruct());
}

const TCHAR* TestClientLabel = TEXT("Test");

/**
 * Opens the test's own handle. It's interactive, so that Apply and Discard leave it open, as they do the
 * asset editor's handle. Script handle lifetime is covered by the session lifecycle test.
 */
UMetaHumanCollectionSessionHandle* OpenTestCollectionSession(UMetaHumanCollectionEditingSubsystem* Subsystem, UMetaHumanCollection* Collection)
{
	return Subsystem->OpenCollectionSessionHandle(Collection, EMetaHumanSessionClientKind::Interactive, TestClientLabel);
}

UMetaHumanInstanceSessionHandle* OpenTestInstanceSession(UMetaHumanCollectionEditingSubsystem* Subsystem, UMetaHumanInstance* Instance)
{
	return Subsystem->OpenInstanceSessionHandle(Instance, EMetaHumanSessionClientKind::Interactive, TestClientLabel);
}

/**
 * Runs a Python script that can use 'subsystem' and expect_error(call, fragment), which checks that the call
 * raises an exception whose message contains the fragment. Reports the script's error as a test failure.
 */
bool RunTestPython(FAutomationTestBase& Test, const TCHAR* Label, const FString& Script)
{
	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	if (!Test.TestTrue(TEXT("The test requires Python"), Python && Python->IsPythonAvailable()))
	{
		return false;
	}
	FPythonCommandEx Command;
	Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	Command.Command = FString(TEXT(
		"import unreal\n"
		"subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem)\n"
		"def expect_error(call, fragment):\n"
		"    try:\n"
		"        call()\n"
		"    except Exception as error:\n"
		"        assert fragment.lower() in str(error).lower(), str(error)\n"
		"    else:\n"
		"        raise AssertionError('Expected error: ' + fragment)\n")) + Script;
	const bool bSucceeded = Python->ExecPythonCommandEx(Command);
	if (!Test.TestTrue(Label, bSucceeded))
	{
		Test.AddError(Command.CommandResult);
	}
	return bSucceeded;
}

struct FTestSpecPair
{
	UMetaHumanCharacterPipelineSpecification* RuntimeSpec = nullptr;
	UMetaHumanCharacterEditorPipelineSpecification* EditorSpec = nullptr;

	bool IsValid() const
	{
		return EditorSpec->IsValid(RuntimeSpec);
	}

	FMetaHumanCharacterPipelineSlot& AddSlot(FName SlotName)
	{
		EditorSpec->SlotEditorData.Add(SlotName);
		return RuntimeSpec->Slots.Add(SlotName);
	}

	FMetaHumanCharacterPipelineSlotEditorData& EditorData(FName SlotName)
	{
		return EditorSpec->SlotEditorData.FindChecked(SlotName);
	}
};

/**
 * Counts the toolkit's assembly-failure reports. With the mock pipeline every assembly request fails,
 * so this observes assembly requests through the toolkit's real failure path.
 */
class FScopedAssemblyFailureCounter : public FOutputDevice
{
public:
	FScopedAssemblyFailureCounter()
	{
		GLog->AddOutputDevice(this);
	}

	virtual ~FScopedAssemblyFailureCounter() override
	{
		GLog->RemoveOutputDevice(this);
	}

	virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		if (FCString::Strstr(Message, TEXT("Failed to assemble MetaHuman Instance")))
		{
			++Count;
		}
	}

	// Receive messages synchronously, so counts are current when the test reads them.
	virtual bool CanBeUsedOnAnyThread() const override
	{
		return true;
	}

	virtual bool CanBeUsedOnMultipleThreads() const override
	{
		return true;
	}

	int32 GetCount() const
	{
		return Count;
	}

private:
	std::atomic<int32> Count = 0;
};

FTestSpecPair MakeSpecPair()
{
	return FTestSpecPair
	{
		.RuntimeSpec = NewObject<UMetaHumanCharacterPipelineSpecification>(),
		.EditorSpec = NewObject<UMetaHumanCharacterEditorPipelineSpecification>()
	};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCharacterPipelineSpecificationTest, 
	"MetaHuman.Creator.Pipeline.Specification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCharacterPipelineSpecificationTest::RunTest(const FString& InParams)
{
	// Test basic functionality of virtual slots and supported asset types
	{
		FTestSpecPair Pair = MakeSpecPair();

		{
			FMetaHumanCharacterPipelineSlot& Slot = Pair.AddSlot("VirtualA");
			// This slot can support a different type from A, as long as it inherits from one of 
			// A's supported types.
			Pair.EditorData("VirtualA").SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
			Slot.TargetSlot = "A";

			UTEST_TRUE("A slot with a target slot is virtual", Slot.IsVirtual());
		}

		UTEST_FALSE("The slot targeted by a virtual slot must exist", Pair.IsValid());

		{
			FMetaHumanCharacterPipelineSlot& Slot = Pair.AddSlot("A");
			Pair.EditorData("A").SupportedPrincipalAssetTypes.Add(USkinnedAsset::StaticClass());
			Pair.EditorData("A").SupportedPrincipalAssetTypes.Add(UStaticMesh::StaticClass());

			UTEST_FALSE("A slot without a target slot is real", Slot.IsVirtual());
		}
		
		UTEST_TRUE("A virtual slot can support a principal asset of a derived type of the target slot", Pair.IsValid());

		{
			FMetaHumanCharacterPipelineSlot& Slot = Pair.AddSlot("VirtualVirtualA");
			Pair.EditorData("VirtualVirtualA").SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
			Slot.TargetSlot = "VirtualA";

			UTEST_TRUE("A virtual slot can target a virtual slot", Pair.IsValid());

			Pair.EditorData("VirtualVirtualA").SupportedPrincipalAssetTypes.Reset();
			Pair.EditorData("VirtualVirtualA").SupportedPrincipalAssetTypes.Add(USkinnedAsset::StaticClass());

			UTEST_FALSE("A virtual slot may only support principal assets that are supported by the target slot, "
				"even if the underlying real slot could support other types", Pair.IsValid());
		}
	}

	// Test multiple selection rules
	{
		FTestSpecPair Pair = MakeSpecPair();

		{
			FMetaHumanCharacterPipelineSlot& SlotA = Pair.AddSlot("A");
			Pair.EditorData("A").SupportedPrincipalAssetTypes.Add(USkinnedAsset::StaticClass());
			SlotA.bAllowsMultipleSelection = false;
		}

		{
			FMetaHumanCharacterPipelineSlot& SlotVirtualA = Pair.AddSlot("VirtualA");
			Pair.EditorData("VirtualA").SupportedPrincipalAssetTypes.Add(USkinnedAsset::StaticClass());
			SlotVirtualA.TargetSlot = "A";
			SlotVirtualA.bAllowsMultipleSelection = false;

			UTEST_TRUE("A virtual slot may target a slot if neither of them allow multiple selection", Pair.IsValid());

			SlotVirtualA.bAllowsMultipleSelection = true;

			UTEST_FALSE("A virtual slot may not allow multiple selection if its target doesn't", Pair.IsValid());
			Pair.RuntimeSpec->Slots["A"].bAllowsMultipleSelection = true;

			UTEST_TRUE("A virtual slot may target a slot if both of them allow multiple selection", Pair.IsValid());
						
			SlotVirtualA.bAllowsMultipleSelection = false;

			UTEST_TRUE("A virtual slot that doesn't allow multiple selection may target a slot that does", Pair.IsValid());
		}
	}

	// Test cycle detection
	{
		FTestSpecPair Pair = MakeSpecPair();
		
		{
			FMetaHumanCharacterPipelineSlot& SlotA = Pair.AddSlot("A");
			Pair.EditorData("A").SupportedPrincipalAssetTypes.Add(USkinnedAsset::StaticClass());
			SlotA.TargetSlot = "A";

			UTEST_FALSE("A slot may not target itself", Pair.IsValid());
			SlotA.TargetSlot = NAME_None;
		}

		{
			FMetaHumanCharacterPipelineSlot& SlotVirtualA = Pair.AddSlot("VirtualA");
			Pair.EditorData("VirtualA").SupportedPrincipalAssetTypes.Add(USkinnedAsset::StaticClass());
			SlotVirtualA.TargetSlot = "A";
			Pair.RuntimeSpec->Slots["A"].TargetSlot = "VirtualA";

			UTEST_FALSE("A chain of virtual slots must terminate in a real slot", Pair.IsValid());
			Pair.RuntimeSpec->Slots["A"].TargetSlot = NAME_None;
		}

		{
			FMetaHumanCharacterPipelineSlot& SlotB = Pair.AddSlot("B");
			Pair.EditorData("B").SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
			SlotB.TargetSlot = "A";
		}

		UTEST_FALSE("Multiple virtual slots may not target the same real slot if it doesn't allow multiple selection", Pair.IsValid());
		Pair.RuntimeSpec->Slots["A"].bAllowsMultipleSelection = true;

		UTEST_TRUE("Multiple virtual slots may target the same real slot", Pair.IsValid());

		{
			FMetaHumanCharacterPipelineSlot& SlotC = Pair.AddSlot("C");
			Pair.EditorData("C").SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
			SlotC.TargetSlot = "B";
		}

		{
			FMetaHumanCharacterPipelineSlot& SlotD = Pair.AddSlot("D");
			Pair.EditorData("D").SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
			SlotD.TargetSlot = "C";
		}

		UTEST_TRUE("Longer virtual slot chains are allowed", Pair.IsValid());
		Pair.RuntimeSpec->Slots["A"].TargetSlot = "D";

		UTEST_FALSE("Cycles are detected in longer virtual slot chains", Pair.IsValid());
		Pair.RuntimeSpec->Slots["A"].TargetSlot = "C";

		UTEST_FALSE("Cycles are detected in part of a longer virtual slot chain", Pair.IsValid());
		
		Pair.RuntimeSpec->Slots.KeySort(FNameLexicalLess());

		UTEST_FALSE("Cycles are detected when slots are in ascending alphabetical order", Pair.IsValid());
		Pair.RuntimeSpec->Slots.KeySort(FNameLexicalNotLess());

		UTEST_FALSE("Cycles are detected when slots are in descending alphabetical order", Pair.IsValid());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCharacterCollectionTest,
	"MetaHuman.Creator.Collection.Basic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCharacterCollectionTest::RunTest(const FString& InParams)
{
	const FName SlotA("A");

	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>();

	UMetaHumanCharacterPipelineSpecification* Spec = NewObject<UMetaHumanCharacterPipelineSpecification>();
	UMetaHumanCharacterEditorPipelineSpecification* EditorSpec = NewObject<UMetaHumanCharacterEditorPipelineSpecification>();
	{
		Spec->Slots.Add(SlotA);
		FMetaHumanCharacterPipelineSlotEditorData& SlotEditorData = EditorSpec->SlotEditorData.Add(SlotA);
		SlotEditorData.SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
	}
	
	UMetaHumanCharacterTestPipeline* Pipeline = NewObject<UMetaHumanCharacterTestPipeline>();
	Pipeline->SetSpecification(Spec);
	Collection->SetPipeline(Pipeline);

	UMetaHumanCharacterTestEditorPipeline* EditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline());
	EditorPipeline->SetSpecification(EditorSpec);

	const USkeletalMesh* Asset = NewObject<USkeletalMesh>();
	const FAssetData AssetData(Asset);

	UTEST_TRUE("Test pipeline accepts an asset of the correct type", Pipeline->GetEditorPipeline()->IsPrincipalAssetClassCompatibleWithSlot(SlotA, Asset->GetClass()));

	FMetaHumanPaletteItemKey AssetItemKey;
	UTEST_TRUE("An item may be added to a collection from its principal asset", Collection->TryAddItemFromPrincipalAsset(SlotA, Asset, AssetItemKey));
	FMetaHumanCharacterPaletteItem Item;
	UTEST_TRUE("An item that exists can be found from its key", Collection->TryFindItem(AssetItemKey, Item));
	UTEST_SAME_PTR("Test pipeline sets the principal asset correctly on a new item", Item.LoadPrincipalAssetSynchronous(), CastChecked<UObject>(Asset));
	UTEST_EQUAL("Test pipeline sets the slot name correctly on a new item", Item.SlotName, SlotA);

	UTEST_FALSE("The exact same item may not be added twice", Collection->TryAddItem(Item));

	const FName FirstGeneratedVariation = Collection->GenerateUniqueVariationName(Item.GetItemKey());
	UTEST_NOT_EQUAL("A variation change is suggested when adding the same item twice", FirstGeneratedVariation, Item.Variation);

	// Note that this doesn't modify the item already added to the collection, because TryAddItem
	// takes a copy of the item.
	Item.Variation = FirstGeneratedVariation;

	UTEST_TRUE("The same item may be added with a variation change", Collection->TryAddItem(Item));

	const FName SecondGeneratedVariation = Collection->GenerateUniqueVariationName(Item.GetItemKey());
	UTEST_NOT_EQUAL("The third matching item to be added is given a different variation from the original item", SecondGeneratedVariation, Item.Variation);
	UTEST_NOT_EQUAL("The third matching item to be added is given a different variation from the second item", SecondGeneratedVariation, FirstGeneratedVariation);

	Item.Variation = SecondGeneratedVariation;

	UTEST_TRUE("The third matching item may be added with a variation change", Collection->TryAddItem(Item));

	Collection->RemoveAllItemsForSlot(SlotA);
	UTEST_EQUAL("Removing all items for the only slot removes all items in the collection", Collection->GetItems().Num(), 0);

	Item.Variation = NAME_None;
	UTEST_TRUE("Add item with no variation", Collection->TryAddItem(Item));

	Item.Variation.SetNumber(1);
	UTEST_TRUE("Add item with variation number 1", Collection->TryAddItem(Item));

	Item.Variation.SetNumber(2);
	UTEST_TRUE("Add item with variation number 2", Collection->TryAddItem(Item));

	Item.Variation.SetNumber(MAX_int32);
	UTEST_TRUE("Add item with variation number MAX_int32", Collection->TryAddItem(Item));
	
	const FName MaxIntGeneratedVariation = Collection->GenerateUniqueVariationName(Item.GetItemKey());
	Item.Variation = MaxIntGeneratedVariation;
	UTEST_FALSE("The variation generator can successfully generate a unique item variation starting from MAX_int32", Collection->ContainsItem(Item.GetItemKey()));
	UTEST_TRUE("An item can be added to a collection that doesn't already contain it", Collection->TryAddItem(Item));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanWardrobeItemPythonPipelineTest,
	"MetaHuman.Creator.WardrobeItem.PythonPipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanWardrobeItemPythonPipelineTest::RunTest(const FString& InParams)
{
	UMetaHumanWardrobeItem* WardrobeItem = NewObject<UMetaHumanWardrobeItem>(GetTransientPackage());
	TestNull(TEXT("A new Wardrobe Item has no pipeline"), WardrobeItem->K2_GetPipeline());

	WardrobeItem->SetPipelineFromClass(UMetaHumanCharacterTestItemPipeline::StaticClass());
	UMetaHumanItemPipeline* Pipeline = WardrobeItem->K2_GetPipeline();
	TestNotNull(TEXT("The requested pipeline was instantiated"), Pipeline);
	if (!Pipeline)
	{
		return false;
	}

	TestTrue(TEXT("The pipeline has the requested class"), Pipeline->IsA<UMetaHumanCharacterTestItemPipeline>());
	TestTrue(TEXT("The pipeline is owned by its Wardrobe Item"), Pipeline->GetOuter() == WardrobeItem);
	TestTrue(TEXT("The native pipeline accessor sees the same instance"), WardrobeItem->GetPipeline() == Pipeline);

	WardrobeItem->SetPipelineFromClass(UMetaHumanCharacterTestItemPipeline::StaticClass());
	TestTrue(TEXT("Reassigning creates a new instance"), WardrobeItem->K2_GetPipeline() != Pipeline);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionPythonGettersTest,
	"MetaHuman.Creator.Collection.PythonGetters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionPythonGettersTest::RunTest(const FString& InParams)
{
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(GetTransientPackage());
	TestNotNull(TEXT("The Collection has a default Instance"), Collection->K2_GetDefaultInstance());
	TestNull(TEXT("A new Collection has no pipeline"), Collection->GetMutablePipeline());

	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCollectionPipeline* Pipeline = Collection->GetMutablePipeline();
	TestNotNull(TEXT("The pipeline getter returns the assigned pipeline"), Pipeline);
	if (!Pipeline)
	{
		return false;
	}
	TestTrue(TEXT("The pipeline getter matches the native accessor"), Pipeline == Collection->GetPipeline());
	TestTrue(TEXT("The default Instance getter matches the native accessor"), Collection->K2_GetDefaultInstance() == Collection->GetMutableDefaultInstance());

	UMetaHumanWardrobeItem* WardrobeItem = NewObject<UMetaHumanWardrobeItem>(Collection);
	WardrobeItem->PrincipalAsset = FSoftObjectPath(NewObject<USkeletalMesh>());
	FMetaHumanCharacterPaletteItem Item;
	Item.WardrobeItem = WardrobeItem;
	Item.SlotName = TEXT("Item");
	Item.DisplayName = FText::FromString(TEXT("Python Authoring Test"));
	UTEST_TRUE("The item is added through the native validated path", Collection->TryAddItem(Item));
	TestEqual(TEXT("GetItems returns one item"), Collection->GetItems().Num(), 1);
	FMetaHumanCharacterPaletteItem FoundItem;
	UTEST_TRUE("TryFindItem finds the item", Collection->TryFindItem(Item.GetItemKey(), FoundItem));
	TestEqual(TEXT("TryFindItem returns the item"), FoundItem.DisplayName.ToString(), FString(TEXT("Python Authoring Test")));
	TestFalse(TEXT("TryFindItem reports a missing item"), Collection->TryFindItem(FMetaHumanPaletteItemKey(), FoundItem));
	TestFalse(TEXT("A new Collection is unbuilt"), Collection->IsBuilt());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionEditingSessionSafetyTest,
	"MetaHuman.Creator.Collection.EditingSessionSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionEditingSessionSafetyTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(TEXT("/Engine/Transient/MetaHumanCollectionEditingSafety"));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone);
	UMetaHumanCollectionEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* Session = OpenTestCollectionSession(EditingSubsystem, Collection);
	TestNotNull(TEXT("A persistent Collection gets an authoring session"), Session);
	if (!Session)
	{
		return false;
	}
	TestTrue(TEXT("Opening the same Collection reuses its session"), OpenTestCollectionSession(EditingSubsystem, Collection) == Session);
	int32 SessionChangeCount = 0;
	int32 SessionApplyCount = 0;
	Session->GetSession()->OnSessionChanged.AddLambda([&SessionChangeCount]() { ++SessionChangeCount; });
	Session->GetSession()->OnChangesApplied.AddLambda([&SessionApplyCount](bool) { ++SessionApplyCount; });
	USkeletalMesh* UnrelatedSubobject = NewObject<USkeletalMesh>(Collection, NAME_None, RF_Public);
	TestFalse(TEXT("Applying a Collection without a pipeline reports failure"), Session->ApplyChanges());
	TestFalse(TEXT("Failed build cleanup leaves objects that aren't build output alone"), UnrelatedSubobject->HasAnyFlags(RF_Transient));
	TestFalse(TEXT("A failed no-pipeline Apply keeps built data absent"), Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("A failed no-pipeline Apply keeps the session ready for retry"), Session->HasCollectionEdits());
	TestTrue(TEXT("Failed Apply notifies an open editor of the pending correction"), SessionChangeCount > 0);
	TestTrue(TEXT("A failed no-pipeline Apply keeps Production quality"), Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production);
	TestNotNull(TEXT("The working Collection is a separate object"), Session->GetStagedCollection());
	TestTrue(TEXT("The working Collection does not alias the saved asset"), Session->GetStagedCollection() != Collection);
	TestTrue(TEXT("The working Instance refers to the working Collection"), Session->GetStagedInstance()->GetMetaHumanCollection() == Session->GetStagedCollection());

	const FProperty* PipelineProperty = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), TEXT("Pipeline"));
	TestNotNull(TEXT("The Collection has a reflected Pipeline property"), PipelineProperty);
	if (PipelineProperty)
	{
		TestFalse(TEXT("Committed Pipeline cannot be edited"), Collection->CanEditChange(PipelineProperty));
		TestTrue(TEXT("Staged Pipeline can be edited"), Session->GetStagedCollection()->CanEditChange(PipelineProperty));
	}
	const FProperty* SelectionProperty = FindFProperty<FProperty>(UMetaHumanInstance::StaticClass(), TEXT("SlotSelections"));
	if (SelectionProperty)
	{
		TestFalse(TEXT("Committed default Instance selections cannot be edited"), Collection->GetMutableDefaultInstance()->CanEditChange(SelectionProperty));
		TestTrue(TEXT("Staged default Instance selections can be edited"), Session->GetStagedInstance()->CanEditChange(SelectionProperty));
	}

	TestTrue(TEXT("An incomplete Collection has no built data"), !Collection->GetBuiltData().IsValid());
	Session->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	TestTrue(TEXT("Applying the staged Collection builds Production output"), Session->ApplyChanges());
	TestTrue(TEXT("Successful Apply leaves the Collection built"), Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("Successful Apply uses Production quality"), Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production);
	TestTrue(TEXT("Successful Apply clears session dirty state"), !Session->HasUnappliedEdits());
	TestTrue(TEXT("Successful Apply notifies the open editor after staging is synchronized"), SessionApplyCount > 0);

	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(true);
	Session->NotifyStagedCollectionModified();
	TestFalse(TEXT("A failed Production build is reported to the caller"), Session->ApplyChanges());
	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);
	TestTrue(TEXT("A failed build leaves the committed Collection explicitly unbuilt"), !Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("A failed build retains staged edits for correction"), Session->HasCollectionEdits());
	TestTrue(TEXT("A failed build keeps the committed Collection at Production quality"), Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production);
	TestTrue(TEXT("A corrected staged Collection can rebuild successfully"), Session->ApplyChanges());
	TestTrue(TEXT("Rebuilt Collection output is valid again"), Collection->GetBuiltData().IsValid());
	TestFalse(TEXT("The corrected Apply clears dirty state before Python property editing"), Session->HasUnappliedEdits());
	const int32 ApplyCountBeforeExternalBuild = SessionApplyCount;
	EMetaHumanBuildStatus ExternalBuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda(
		[&ExternalBuildStatus](EMetaHumanBuildStatus Status)
		{
			ExternalBuildStatus = Status;
		}));
	TestTrue(TEXT("External Production rebuild succeeds"), ExternalBuildStatus == EMetaHumanBuildStatus::Succeeded);
	TestTrue(TEXT("Clean session resynchronizes after external Production rebuild"), SessionApplyCount > ApplyCountBeforeExternalBuild && !Session->HasUnappliedEdits());
	const FProperty* DirectUnpackProperty = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackFolderPath));
	if (TestNotNull(TEXT("Built Collection exposes direct unpack setting"), DirectUnpackProperty))
	{
		const int32 ApplyCountBeforeDirectSetting = SessionApplyCount;
		Session->GetStagedCollection()->UnpackFolderPath = TEXT("NoProductionRebuild");
		FPropertyChangedEvent DirectUnpackEvent(const_cast<FProperty*>(DirectUnpackProperty));
		Session->GetStagedCollection()->PostEditChangeProperty(DirectUnpackEvent);
		TestEqual(TEXT("Direct setting commits on a built Collection"), Collection->UnpackFolderPath, FString(TEXT("NoProductionRebuild")));
		TestTrue(TEXT("Direct setting preserves valid Production built data"), Collection->GetBuiltData().IsValid());
		TestFalse(TEXT("Direct setting does not mark the session for Apply"), Session->HasUnappliedEdits());
		TestEqual(TEXT("Direct setting does not invoke the Apply callback"), SessionApplyCount, ApplyCountBeforeDirectSetting);
	}

	const int32 ChangeCountBeforeStagedEdit = SessionChangeCount;
	const FProperty* ValuesProperty = FindFProperty<FProperty>(UMetaHumanCharacterTestPipeline::StaticClass(), TEXT("EditingSafetyValues"));
	TestNotNull(TEXT("The test pipeline exposes an editable array property"), ValuesProperty);
	if (ValuesProperty)
	{
		TestFalse(TEXT("Committed pipeline rejects property edits"), Collection->GetMutablePipeline()->CanEditChange(ValuesProperty));
		TestTrue(TEXT("Staged pipeline accepts property edits"), Session->GetStagedPipeline()->CanEditChange(ValuesProperty));
	}
	const FProperty* EditorPipelineProperty = FindFProperty<FProperty>(UMetaHumanCharacterTestPipeline::StaticClass(), TEXT("EditorPipeline"));
	if (EditorPipelineProperty)
	{
		TestFalse(TEXT("Committed pipeline rejects editor pipeline edits"), Collection->GetMutablePipeline()->CanEditChange(EditorPipelineProperty));
	}
	const FProperty* UnpackProperty = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), TEXT("UnpackFolderPath"));
	if (UnpackProperty)
	{
		TestTrue(TEXT("Committed Collection permits classified unpack settings"), Collection->CanEditChange(UnpackProperty));
	}

	if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get(); Python && Python->IsPythonAvailable())
	{
		IConsoleVariable* EnforcementCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Editor.Scripting.EnforceEditorPropertyAccess"));
		if (!TestNotNull(TEXT("Editor property-access enforcement switch exists"), EnforcementCVar))
		{
			return false;
		}
		const int32 PreviousEnforcement = EnforcementCVar->GetInt();
		EnforcementCVar->Set(1, ECVF_SetByCode);
		ON_SCOPE_EXIT
		{
			EnforcementCVar->Set(PreviousEnforcement, ECVF_SetByCode);
		};
		FPythonCommandEx PythonCommand;
		PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		PythonCommand.Command = FString::Printf(TEXT("import unreal\ncollection = unreal.load_object(None, '%s')\nassert collection is not None\nbefore = collection.get_editor_property('pipeline')\ntry:\n    collection.set_editor_property('pipeline', None)\n    raise AssertionError('direct mutation was accepted')\nexcept Exception as error:\n    assert 'CanEditChange' in str(error), str(error)\nassert collection.get_editor_property('pipeline') == before\npipeline = unreal.MetaHumanCharacterTestPipeline.cast(before)\ntry:\n    pipeline.set_editor_property('editing_safety_values', [1])\n    raise AssertionError('persistent pipeline edit was accepted')\nexcept Exception as error:\n    assert 'CanEditChange' in str(error), str(error)\nassert len(pipeline.get_editor_property('editing_safety_values')) == 0\ndef expect_refusal(call, expected):\n    try:\n        call()\n        raise AssertionError('direct mutation was accepted')\n    except Exception as error:\n        assert expected in str(error), str(error)\nexpect_refusal(lambda: collection.try_add_item_from_wardrobe_item('A', None), 'is an asset')\nexpect_refusal(lambda: collection.get_default_instance().set_single_slot_selection('A', unreal.MetaHumanPaletteItemKey()), 'is an asset')\nexpect_refusal(lambda: collection.get_default_instance().set_meta_human_collection(None), 'is an asset')\nassert collection.get_default_instance().get_meta_human_collection() == collection\nsession = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_collection_session(collection, 'PythonTest')\nassert session is not None\nassert session.get_staged_collection() is not collection\nexpect_refusal(lambda: session.get_staged_collection().try_add_item_from_wardrobe_item('A', None), 'staged copy')\nexpect_refusal(lambda: session.get_staged_instance().try_add_slot_selection(unreal.MetaHumanPipelineSlotSelection('A', unreal.MetaHumanPaletteItemKey())), 'staged copy')\nstaged_pipeline = unreal.MetaHumanCharacterTestPipeline.cast(session.get_staged_pipeline())\nstaged_pipeline.set_editor_property('editing_safety_values', [7])\nassert len(pipeline.get_editor_property('editing_safety_values')) == 0\nassert len(staged_pipeline.get_editor_property('editing_safety_values')) == 1\n"), *Collection->GetPathName());
		if (!TestTrue(TEXT("Enforced Python editor property access rejects committed edits and allows staged edits"), Python->ExecPythonCommandEx(PythonCommand)))
		{
			AddError(PythonCommand.CommandResult);
		}
		TestTrue(TEXT("Staged pipeline property notifications mark the session dirty"), Session->HasCollectionEdits());
		TestTrue(TEXT("Staged Python edits notify an open Collection editor"), SessionChangeCount > ChangeCountBeforeStagedEdit);
	}
	else if (ValuesProperty)
	{
		UMetaHumanCharacterTestPipeline* StagedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
		StagedPipeline->EditingSafetyValues = { 7 };
		FPropertyChangedEvent StagedPipelineEvent(const_cast<FProperty*>(ValuesProperty));
		StagedPipeline->PostEditChangeProperty(StagedPipelineEvent);
		TestTrue(TEXT("Native staged Pipeline property edits mark the session dirty"), Session->HasCollectionEdits());
		TestTrue(TEXT("Native staged Pipeline property edits notify the open editor"), SessionChangeCount > ChangeCountBeforeStagedEdit);
	}
	const int32 ApplyCountBeforeDirtyExternalBuild = SessionApplyCount;
	EMetaHumanBuildStatus DirtyExternalBuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda(
		[&DirtyExternalBuildStatus](EMetaHumanBuildStatus Status)
		{
			DirtyExternalBuildStatus = Status;
		}));
	TestTrue(TEXT("External Production rebuild while session is dirty succeeds"), DirtyExternalBuildStatus == EMetaHumanBuildStatus::Succeeded);
	TestTrue(TEXT("External build does not overwrite dirty staged Python edits"), SessionApplyCount == ApplyCountBeforeDirtyExternalBuild && Session->HasCollectionEdits());

	TestTrue(TEXT("Applying the staged Pipeline property edit succeeds"), Session->ApplyChanges());
	TestTrue(TEXT("The Collection remains built after the staged Pipeline edit"), Collection->GetBuiltData().IsValid());
	TestFalse(TEXT("Applying the staged Pipeline edit clears dirty state"), Session->HasUnappliedEdits());
	TestTrue(TEXT("Session Apply broadcasts each successful commit"), SessionApplyCount >= 3);
	Session->GetSession()->OnSessionChanged.Clear();
	Session->GetSession()->OnChangesApplied.Clear();

	UMetaHumanInstance* StandaloneInstance = NewObject<UMetaHumanInstance>(Package, TEXT("StandaloneInstance"), RF_Public | RF_Standalone);
	StandaloneInstance->SetMetaHumanCollection(Collection);
	if (SelectionProperty)
	{
		TestFalse(TEXT("Committed standalone Instance properties require a session"), StandaloneInstance->CanEditChange(SelectionProperty));
	}
	UMetaHumanInstanceSessionHandle* InstanceSession = OpenTestInstanceSession(EditingSubsystem, StandaloneInstance);
	TestNotNull(TEXT("A standalone Instance opens a shared editing session"), InstanceSession);
	if (!InstanceSession)
	{
		return false;
	}
	TestTrue(TEXT("Opening the same Instance reuses its session"), OpenTestInstanceSession(EditingSubsystem, StandaloneInstance) == InstanceSession);
	TestTrue(TEXT("Standalone Instance staging is separate from the committed asset"), InstanceSession->GetStagedInstance() != StandaloneInstance);
	TestTrue(TEXT("Standalone Instance staging keeps its Collection"), InstanceSession->GetStagedInstance()->GetMetaHumanCollection() == Collection);
	TestTrue(TEXT("Standalone Instance session observes the referenced Collection"), InstanceSession->GetSession()->GetObservedCollection() == Collection);
	int32 ReferencedCollectionRebuildNotifications = 0;
	InstanceSession->GetSession()->OnSessionChanged.AddLambda([&ReferencedCollectionRebuildNotifications]() { ++ReferencedCollectionRebuildNotifications; });
	EMetaHumanBuildStatus ReferencedBuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&ReferencedBuildStatus](EMetaHumanBuildStatus Status)
	{
		ReferencedBuildStatus = Status;
	}));
	TestTrue(TEXT("Actual referenced Collection rebuild succeeds"), ReferencedBuildStatus == EMetaHumanBuildStatus::Succeeded);
	TestTrue(TEXT("Referenced Collection rebuild refreshes standalone Instance preview without marking edits"), ReferencedCollectionRebuildNotifications == 1 && !InstanceSession->HasUnappliedEdits());
	InstanceSession->GetSession()->OnSessionChanged.Clear();
	if (SelectionProperty)
	{
		TestTrue(TEXT("Staged standalone Instance properties remain editable"), InstanceSession->GetStagedInstance()->CanEditChange(SelectionProperty));
	}
	int32 InstanceChangeCount = 0;
	int32 InstanceApplyCount = 0;
	InstanceSession->GetSession()->OnSessionChanged.AddLambda([&InstanceChangeCount]() { ++InstanceChangeCount; });
	InstanceSession->GetSession()->OnChangesApplied.AddLambda([&InstanceApplyCount]() { ++InstanceApplyCount; });
	if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get(); Python && Python->IsPythonAvailable())
	{
		IConsoleVariable* EnforcementCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Editor.Scripting.EnforceEditorPropertyAccess"));
		if (!TestNotNull(TEXT("Standalone Instance test has editor property-access enforcement"), EnforcementCVar))
		{
			return false;
		}
		const int32 PreviousEnforcement = EnforcementCVar->GetInt();
		EnforcementCVar->Set(1, ECVF_SetByCode);
		ON_SCOPE_EXIT
		{
			EnforcementCVar->Set(PreviousEnforcement, ECVF_SetByCode);
		};
		FPythonCommandEx PythonCommand;
		PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		PythonCommand.Command = FString::Printf(TEXT("import unreal\ninstance = unreal.load_object(None, '%s')\nsession = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_instance_session(instance, 'PythonTest')\nassert session is not None\nassert session.get_staged_instance() is not instance\ntry:\n    instance.set_editor_property('should_cook_as_assembled', instance.get_editor_property('should_cook_as_assembled'))\n    raise AssertionError('direct persistent Instance property mutation was accepted')\nexcept Exception as error:\n    assert 'CanEditChange' in str(error), str(error)\nstaged = session.get_staged_instance()\nfor target, expected in ((instance, 'is an asset'), (staged, 'staged copy')):\n    try:\n        target.set_single_slot_selection('A', unreal.MetaHumanPaletteItemKey())\n        raise AssertionError('direct selection mutation was accepted')\n    except Exception as error:\n        assert expected in str(error) and 'set_slot_selection' in str(error), str(error)\nassert not session.has_unapplied_edits(), 'refused mutations must not dirty the session'\nstaged.set_editor_property('should_cook_as_assembled', unreal.MetaHumanInstanceCookBehavior.YES)\n"), *StandaloneInstance->GetPathName());
		if (!TestTrue(TEXT("Embedded Python opens and marks the shared standalone Instance session"), Python->ExecPythonCommandEx(PythonCommand)))
		{
			AddError(PythonCommand.CommandResult);
		}
	}
	else
	{
		InstanceSession->NotifyStagedInstanceModified();
	}
	TestTrue(TEXT("Standalone staged Instance writes notify an open editor"), InstanceSession->HasUnappliedEdits() && InstanceChangeCount > 0);
	TestTrue(TEXT("Standalone Instance Apply succeeds"), InstanceSession->ApplyChanges());
	TestTrue(TEXT("Standalone Instance Apply clears dirty state and notifies the editor"), !InstanceSession->HasUnappliedEdits() && InstanceApplyCount == 1);
	InstanceSession->GetSession()->OnSessionChanged.Clear();
	InstanceSession->GetSession()->OnChangesApplied.Clear();
	const UMetaHumanInstanceEditingSession* ReleasedInstanceSession = InstanceSession->GetSession();
	EditingSubsystem->ReleaseInstanceSession(StandaloneInstance, false);
	TestFalse(TEXT("A released Instance session closes its handles"), InstanceSession->IsOpen());
	TestFalse(TEXT("A closed Instance session handle cannot apply retained edits"), InstanceSession->ApplyChanges());
	TestTrue(TEXT("A clean closed Instance session is replaced on reopen"), OpenTestInstanceSession(EditingSubsystem, StandaloneInstance)->GetSession() != ReleasedInstanceSession);
	EditingSubsystem->ReleaseInstanceSession(StandaloneInstance, true);
	const UMetaHumanCollectionEditingSession* ReleasedCollectionSession = Session->GetSession();
	EditingSubsystem->ReleaseCollectionSession(Collection, true);
	TestFalse(TEXT("A discarded Collection session handle cannot apply retained edits"), Session->ApplyChanges());
	TestTrue(TEXT("A discarded Collection session is replaced on reopen"), OpenTestCollectionSession(EditingSubsystem, Collection)->GetSession() != ReleasedCollectionSession);
	EditingSubsystem->ReleaseCollectionSession(Collection, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionUndoCoordinationTest,
	"MetaHuman.Creator.Collection.UndoCoordination",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionUndoCoordinationTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanUndo_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
		UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);
	};
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* OldPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	UMetaHumanCharacterTestEditorPipeline* OldEditor = CastChecked<UMetaHumanCharacterTestEditorPipeline>(OldPipeline->GetMutableEditorPipeline());
	TestTrue(TEXT("A transactional Collection's code-created Pipeline is transactional"), OldPipeline->HasAnyFlags(RF_Transactional));
	TestTrue(TEXT("A transactional Collection's default editor pipeline is transactional"), OldEditor->HasAnyFlags(RF_Transactional));
	OldPipeline->SetFlags(RF_Public | RF_Standalone);
	OldEditor->SetFlags(RF_Public | RF_Standalone);
	OldPipeline->EditingSafetyValues = { 10 };
	OldEditor->EditingSafetyValue = 20;
	OldPipeline->TransientScratchSpecification = NewObject<UMetaHumanCharacterPipelineSpecification>(OldPipeline, TEXT("IntentionalScratch"), RF_Transient | RF_Public | RF_Standalone);
	UMetaHumanCharacterPipelineSpecification* IntentionalScratch = OldPipeline->TransientScratchSpecification;
	OldEditor->bGenerateTestAsset = true;
	const EObjectFlags PersistenceFlags = RF_Transient | RF_Public | RF_Standalone;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete());
	TestTrue(TEXT("Undo fixture starts Production-built without a session"), Collection->IsBuilt());
	UMetaHumanCharacterTestGeneratedAsset* FirstOutput = UMetaHumanCharacterTestEditorPipeline::GetGeneratedTestAsset(Collection);
	// Check for null explicitly instead of using TestNotNull or folding the check into TestTrue. Static analysis
	// can't tell that those return false for a null pointer, so it reports the later dereferences (C6011).
	if (FirstOutput == nullptr)
	{
		AddError(TEXT("Build produced no generated test asset"));
		return false;
	}
	if (!TestFalse(TEXT("Referenced build output is saveable"), FirstOutput->HasAnyFlags(RF_Transient)))
	{
		return false;
	}
	const EObjectFlags OldPipelineFlags = OldPipeline->GetFlags() & PersistenceFlags;
	const EObjectFlags OldEditorFlags = OldEditor->GetFlags() & PersistenceFlags;
	const EObjectFlags IntentionalFlags = IntentionalScratch->GetFlags() & PersistenceFlags;
	UMetaHumanCharacterTestPipeline* Replacement = nullptr;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "CommittedPipelineUndo", "Replace committed Pipeline"));
		Collection->Modify();
		Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
		Replacement = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
		Replacement->SetFlags(RF_Public | RF_Standalone);
		CastChecked<UMetaHumanCharacterTestEditorPipeline>(Replacement->GetMutableEditorPipeline())->bGenerateTestAsset = true;
		Replacement->EditingSafetyValues = { 30 };
		Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete());
		Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete());
	}
	TestTrue(TEXT("Rebuilding releases the previous build output"), FirstOutput->HasAnyFlags(RF_Transient) && !FirstOutput->HasAnyFlags(RF_Public | RF_Standalone));
	UMetaHumanCharacterTestGeneratedAsset* LatestOutput = UMetaHumanCharacterTestEditorPipeline::GetGeneratedTestAsset(Collection);
	// See the comment on FirstOutput above for why this isn't TestNotNull.
	if (LatestOutput == nullptr)
	{
		AddError(TEXT("Rebuild produced no generated test asset"));
		return false;
	}
	if (!TestTrue(TEXT("The latest build output stays saveable"), LatestOutput != FirstOutput && !LatestOutput->HasAnyFlags(RF_Transient)))
	{
		return false;
	}
	TestEqual(TEXT("Build cleanup leaves the replaced authoring Pipeline alone"), OldPipeline->GetFlags() & PersistenceFlags, OldPipelineFlags);
	TestEqual(TEXT("Build cleanup leaves the replaced editor pipeline alone"), OldEditor->GetFlags() & PersistenceFlags, OldEditorFlags);
	int32 UndoRedoBuilds = 0;
	const FDelegateHandle UndoRedoBuildHandle = Collection->OnCollectionBuilt.AddLambda([&UndoRedoBuilds]()
	{
		++UndoRedoBuilds;
	});
	TestTrue(TEXT("Committed Pipeline replacement undoes without a session"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo reattaches the original Pipeline"), Collection->GetMutablePipeline() == OldPipeline);
	TestEqual(TEXT("Undo restores the Pipeline with its flags intact"), OldPipeline->GetFlags() & PersistenceFlags, OldPipelineFlags);
	TestEqual(TEXT("Undo restores the editor pipeline with its flags intact"), OldEditor->GetFlags() & PersistenceFlags, OldEditorFlags);
	TestEqual(TEXT("Intentional transient scratch flags survive Undo"), IntentionalScratch->GetFlags() & PersistenceFlags, IntentionalFlags);
	TestTrue(TEXT("Undo doesn't resurrect released build output"), FirstOutput->HasAnyFlags(RF_Transient) && !FirstOutput->HasAnyFlags(RF_Public | RF_Standalone));
	TestTrue(TEXT("Undo releases the build output it invalidated"), LatestOutput->HasAnyFlags(RF_Transient) && !LatestOutput->HasAnyFlags(RF_Public | RF_Standalone));
	TestFalse(TEXT("Authoring undo leaves the Collection explicitly unbuilt"), Collection->IsBuilt());
	TestTrue(TEXT("Committed replacement redoes without a session"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redo reattaches the replacement Pipeline"), Collection->GetMutablePipeline() == Replacement);
	TestFalse(TEXT("Redo cannot restore captured stale Production output"), Collection->IsBuilt());
	TestFalse(TEXT("Redo restores replacement nontransience"), Replacement->HasAnyFlags(RF_Transient));
	Collection->OnCollectionBuilt.Remove(UndoRedoBuildHandle);
	TestEqual(TEXT("Undo and Redo never build either Production pipeline"), UndoRedoBuilds, 0);

	UMetaHumanCollectionSessionHandle* Session = OpenTestCollectionSession(Subsystem, Collection);
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "SourceNestedUndo", "Edit committed Pipeline property"));
		Replacement->Modify();
		Replacement->EditingSafetyValues = { 40 };
	}
	TestTrue(TEXT("Active committed nested property undoes"), GEditor->UndoTransaction());
	TestEqual(TEXT("Clean staging resyncs source undo"), CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline())->EditingSafetyValues[0], 30);
	TestFalse(TEXT("Clean source undo does not enable Apply"), Session->HasUnappliedEdits());
	TestTrue(TEXT("Active committed nested property redoes"), GEditor->RedoTransaction());
	TestEqual(TEXT("Clean staging resyncs source redo"), CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline())->EditingSafetyValues[0], 40);
	CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline())->EditingSafetyValues = { 50 };
	Session->NotifyStagedCollectionModified();
	TestTrue(TEXT("Source undo runs while staging has unrelated edits"), GEditor->UndoTransaction());
	TestEqual(TEXT("Dirty source undo preserves staging"), CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline())->EditingSafetyValues[0], 50);
	TestTrue(TEXT("Dirty source undo exposes a conflict"), Session->HasUndoConflict());
	TestFalse(TEXT("Conflicted Apply cannot overwrite committed undo"), Session->ApplyChanges());
	const TValueOrError<void, FText> CommittedUndoConflict = Session->TryApplyChanges(/*bIncludeOtherClientsChanges=*/ true);
	TestTrue(TEXT("Native Apply refuses to overwrite a committed undo conflict"), CommittedUndoConflict.HasError());
	TestTrue(TEXT("A refused native Apply keeps the conflicted edits and handle"), Session->IsOpen() && Session->HasUnappliedEdits());
	TestEqual(TEXT("Rejected Apply leaves restored committed data intact"), Replacement->EditingSafetyValues[0], 30);
	Subsystem->ReleaseCollectionSession(Collection, true);
	TestTrue(TEXT("Source redo remains safe after session closure"), GEditor->RedoTransaction());
	Session = OpenTestCollectionSession(Subsystem, Collection);
	TestTrue(TEXT("Reopened session can explicitly rebuild"), Session->ApplyChanges());

	const FProperty* CookProperty = FindFProperty<FProperty>(UMetaHumanInstance::StaticClass(), TEXT("ShouldCookAsAssembled"));
	UMetaHumanInstance* SourceDefault = Collection->GetMutableDefaultInstance();
	TestTrue(TEXT("The committed default Instance is transactional"), SourceDefault->HasAnyFlags(RF_Transactional));
	const uint8 PreviousCookBehavior = *CookProperty->ContainerPtrToValuePtr<uint8>(SourceDefault);
	UMetaHumanCollectionPipeline* UnchangedStagingPipeline = Session->GetStagedPipeline();
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "DefaultSourceUndo", "Edit committed default Instance"));
		SourceDefault->Modify();
		*CookProperty->ContainerPtrToValuePtr<uint8>(SourceDefault) = static_cast<uint8>(EMetaHumanInstanceCookBehavior::No);
	}
	TestTrue(TEXT("Default Instance source undo succeeds"), GEditor->UndoTransaction());
	TestTrue(TEXT("Default-only undo retains Production output"), Collection->IsBuilt());
	TestEqual(TEXT("Clean default Instance staging resyncs undo"), *CookProperty->ContainerPtrToValuePtr<uint8>(Session->GetStagedInstance()), PreviousCookBehavior);
	TestTrue(TEXT("Default-only undo preserves staged Pipeline identity"), Session->GetStagedPipeline() == UnchangedStagingPipeline);
	TestTrue(TEXT("Default Instance source redo succeeds"), GEditor->RedoTransaction());
	TestTrue(TEXT("Default-only redo retains Production output"), Collection->IsBuilt());
	TestEqual(TEXT("Clean default Instance staging resyncs redo"), *CookProperty->ContainerPtrToValuePtr<uint8>(Session->GetStagedInstance()), static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	TestFalse(TEXT("Default-only source undo/redo stays clean"), Session->HasUnappliedEdits());

	UMetaHumanCharacterTestPipeline* StagedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
	TestTrue(TEXT("The staged Pipeline is transactional"), StagedPipeline->HasAnyFlags(RF_Transactional));
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "StagedPipelineUndo", "Edit staged Pipeline"));
		StagedPipeline->Modify();
		StagedPipeline->EditingSafetyValues = { 60 };
		Session->NotifyStagedCollectionModified();
	}
	TestTrue(TEXT("Active staged Pipeline edit undoes"), GEditor->UndoTransaction());
	TestFalse(TEXT("An active graph undo is not a conflict"), Session->HasUndoConflict());
	TestFalse(TEXT("Undoing the only recorded edit restores the clean session state"), Session->HasUnappliedEdits());
	TestTrue(TEXT("Active staged Pipeline edit redoes"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redoing the edit restores the unapplied-edit state"), Session->HasCollectionEdits());
	const int32 CommittedValueBeforeApply = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues[0];
	TestTrue(TEXT("Transactional staged Pipeline edit applies"), Session->ApplyChanges());
	TestTrue(TEXT("Apply replaces the staged Pipeline graph"), Session->GetStagedPipeline() != StagedPipeline);

	// Apply is its own undoable step, so Undo reverses the Apply rather than the edit before it.
	TestTrue(TEXT("Apply undoes"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undoing Apply puts its edits back into staging without a conflict"), Session->HasCollectionEdits() && !Session->HasUndoConflict());
	TestTrue(TEXT("Undoing Apply restores the staged graph it committed"), Session->GetStagedPipeline() == StagedPipeline && StagedPipeline->EditingSafetyValues[0] == 60);
	TestEqual(TEXT("Undoing Apply restores the committed authoring"), CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues[0], CommittedValueBeforeApply);
	TestFalse(TEXT("Undoing Apply leaves the committed Collection explicitly unbuilt"), Collection->IsBuilt());
	TestTrue(TEXT("Apply redoes"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redoing Apply commits the edits again"), !Session->HasUnappliedEdits() && !Session->HasUndoConflict()
		&& CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues[0] == 60);

	// An untransacted resync (here Discard) replaces the staged graph, so undoing an earlier edit targets a retired graph.
	UMetaHumanCharacterTestPipeline* RetiredStagedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "RetiredGraphUndo", "Edit staged Pipeline before Discard"));
		RetiredStagedPipeline->Modify();
		RetiredStagedPipeline->EditingSafetyValues = { 61 };
		Session->NotifyStagedCollectionModified();
	}
	TestTrue(TEXT("Untransacted Discard succeeds"), Session->DiscardChanges());
	TestTrue(TEXT("Discard replaces the staged Pipeline graph"), Session->GetStagedPipeline() != RetiredStagedPipeline);
	TestTrue(TEXT("Undo targeting the retired staged graph executes"), GEditor->UndoTransaction());
	TestTrue(TEXT("Retired graph undo is a conflict"), Session->HasUndoConflict() && Session->GetSession()->HasRetiredStagingGraphConflict());
	TestTrue(TEXT("Retired graph Apply is refused without an explicit overwrite"), Session->TryApplyChanges().HasError());
	TestEqual(TEXT("Retired graph undo cannot change committed authoring"), CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues[0], 60);
	const TValueOrError<void, FText> RetiredGraphOverwrite = Session->TryApplyChanges(
		/*bIncludeOtherClientsChanges=*/ true,
		/*bOverwriteUndoConflict=*/ true);
	TestTrue(TEXT("Native Apply explicitly overwrites the retired graph conflict"), RetiredGraphOverwrite.HasValue());
	TestFalse(TEXT("Overwriting clears the conflict"), Session->HasUndoConflict() || Session->HasUnappliedEdits());
	TestTrue(TEXT("Overwriting Apply leaves the committed Collection built"), Collection->IsBuilt());

	// Undo audit §6.1: a direct setting, a staged edit and an Apply each undo as one step, in order.
	// Previously Apply wasn't recorded, so undoing the direct setting restored a pre-Apply snapshot.
	const FProperty* FolderProperty = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackFolderPath));
	const FString OriginalFolder = Collection->UnpackFolderPath;
	const FString EditedFolder = OriginalFolder + TEXT("_Edited");
	UMetaHumanCollection* FolderStagedCollection = Session->GetStagedCollection();
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "DirectSettingUndo", "Edit unpack folder"));
		FolderStagedCollection->Modify();
		FolderStagedCollection->UnpackFolderPath = EditedFolder;
		FPropertyChangedEvent FolderEvent(const_cast<FProperty*>(FolderProperty));
		FolderStagedCollection->PostEditChangeProperty(FolderEvent);
	}
	TestEqual(TEXT("The direct setting commits at once"), Collection->UnpackFolderPath, EditedFolder);
	UMetaHumanCharacterTestPipeline* OrderedStagedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
	const int32 OrderedOriginalValue = OrderedStagedPipeline->EditingSafetyValues[0];
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "OrderedStagedEdit", "Edit staged Pipeline after direct setting"));
		OrderedStagedPipeline->Modify();
		OrderedStagedPipeline->EditingSafetyValues = { 62 };
		Session->NotifyStagedCollectionModified();
	}
	TestTrue(TEXT("The staged edit applies"), Session->ApplyChanges());
	const auto GetCommittedValue = [Collection]()
	{
		return CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues[0];
	};
	TestEqual(TEXT("Apply commits the staged edit"), GetCommittedValue(), 62);
	TestTrue(TEXT("Undo reverses the Apply"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undoing Apply keeps the edit pending and the folder edit committed"), GetCommittedValue() == OrderedOriginalValue
		&& Session->HasCollectionEdits() && !Session->HasUndoConflict() && Collection->UnpackFolderPath == EditedFolder);
	TestTrue(TEXT("Undo reverses the staged edit"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undoing the staged edit leaves a clean session"), CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline())->EditingSafetyValues[0] == OrderedOriginalValue
		&& !Session->HasUnappliedEdits() && !Session->HasUndoConflict());
	TestTrue(TEXT("Undo reverses the direct setting"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undoing the direct setting restores only the folder"), Collection->UnpackFolderPath == OriginalFolder
		&& FolderStagedCollection->UnpackFolderPath == OriginalFolder && GetCommittedValue() == OrderedOriginalValue
		&& !Session->HasUnappliedEdits() && !Session->HasUndoConflict());
	Subsystem->ReleaseCollectionSession(Collection, true);

	// Both callback orders must preserve restored staging rather than silently overwriting it.
	for (bool bSourceFirst : { false, true })
	{
		Session = OpenTestCollectionSession(Subsystem, Collection);
		UMetaHumanCharacterTestEditorPipeline* SourceEditor = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Collection->GetMutablePipeline()->GetMutableEditorPipeline());
		UMetaHumanCharacterTestEditorPipeline* StagedEditor = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Session->GetStagedPipeline()->GetMutableEditorPipeline());
		TestTrue(TEXT("Committed and staged editor pipelines are transactional"), SourceEditor->HasAnyFlags(RF_Transactional) && StagedEditor->HasAnyFlags(RF_Transactional));
		{
			const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "MixedUndo", "Edit source and staging"));
			if (bSourceFirst)
			{
				SourceEditor->Modify();
				StagedEditor->Modify();
			}
			else
			{
				StagedEditor->Modify();
				SourceEditor->Modify();
			}
			SourceEditor->EditingSafetyValue = 1;
			StagedEditor->EditingSafetyValue = 2;
		}
		TestFalse(TEXT("Mixed fixture starts with clean session bookkeeping"), Session->HasUnappliedEdits());
		TestTrue(TEXT("Mixed source/stage transaction undoes"), GEditor->UndoTransaction());
		TestTrue(TEXT("Mixed undo is a conflict independent of callback order"), Session->HasUndoConflict());
		TestEqual(TEXT("Mixed undo preserves the restored staged editor object"), StagedEditor->EditingSafetyValue, 0);
		TestFalse(TEXT("Mixed undo Apply is rejected"), Session->ApplyChanges());
		TestFalse(TEXT("Mixed source authoring undo invalidates Production output"), Collection->IsBuilt());
		Subsystem->ReleaseCollectionSession(Collection, true);
	}

	Session = OpenTestCollectionSession(Subsystem, Collection);
	TestTrue(TEXT("Soft reference fixture rebuilds explicitly"), Session->ApplyChanges());
	UMetaHumanCharacterTestPipeline* SoftSourcePipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	UMetaHumanCharacterTestEditorPipeline* SoftSourceNode = NewObject<UMetaHumanCharacterTestEditorPipeline>(SoftSourcePipeline, TEXT("SoftSourceNode"), RF_Public | RF_Standalone | RF_Transactional);
	SoftSourcePipeline->SoftAuthoringObject = SoftSourceNode;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete());
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "SoftSourceUndo", "Edit soft-referenced source node"));
		SoftSourceNode->Modify();
		SoftSourceNode->EditingSafetyValue = 7;
	}
	TestTrue(TEXT("Loaded soft-only source node undoes"), GEditor->UndoTransaction());
	TestFalse(TEXT("Soft-only source undo invalidates Production output"), Collection->IsBuilt());
	TestFalse(TEXT("Soft-only source undo resyncs a clean session"), Session->HasUnappliedEdits());
	UMetaHumanCharacterTestPipeline* SoftStagedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
	UMetaHumanCharacterTestEditorPipeline* SoftStagedNode = NewObject<UMetaHumanCharacterTestEditorPipeline>(SoftStagedPipeline, TEXT("SoftStagedNode"), RF_Standalone | RF_Transactional);
	SoftStagedPipeline->SoftAuthoringObject = SoftStagedNode;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "SoftStagedUndo", "Edit soft-referenced staged node"));
		SoftStagedNode->Modify();
		SoftStagedNode->EditingSafetyValue = 8;
		Session->NotifyStagedCollectionModified();
	}
	TestTrue(TEXT("Loaded soft-only staged node undoes"), GEditor->UndoTransaction());
	TestFalse(TEXT("Live soft-only staging is not mistaken for a retired graph"), Session->HasUndoConflict());
	TestEqual(TEXT("Soft-only staged property is restored"), SoftStagedNode->EditingSafetyValue, 0);
	Subsystem->ReleaseCollectionSession(Collection, true);

	UMetaHumanCollection* OtherCollection = NewObject<UMetaHumanCollection>(Package, TEXT("OtherCollection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionSessionHandle* FirstSession = OpenTestCollectionSession(Subsystem, Collection);
	UMetaHumanCollectionSessionHandle* SecondSession = OpenTestCollectionSession(Subsystem, OtherCollection);
	SecondSession->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	TestTrue(TEXT("Callback fixture has a second Production-built source"), SecondSession->ApplyChanges());
	UMetaHumanCharacterTestPipeline* FirstSource = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	UMetaHumanCharacterTestPipeline* SecondSource = CastChecked<UMetaHumanCharacterTestPipeline>(OtherCollection->GetMutablePipeline());
	FirstSource->SetFlags(RF_Transactional);
	SecondSource->SetFlags(RF_Transactional);
	bool bEditedFirstSession = false;
	bool bEditedSecondSession = false;
	FirstSession->GetSession()->OnChangesApplied.AddLambda([&](bool)
	{
		CastChecked<UMetaHumanCharacterTestPipeline>(SecondSession->GetStagedPipeline())->EditingSafetyValues = { 99 };
		SecondSession->NotifyStagedCollectionModified();
		bEditedSecondSession = true;
	});
	SecondSession->GetSession()->OnChangesApplied.AddLambda([&](bool)
	{
		CastChecked<UMetaHumanCharacterTestPipeline>(FirstSession->GetStagedPipeline())->EditingSafetyValues = { 98 };
		FirstSession->NotifyStagedCollectionModified();
		bEditedFirstSession = true;
	});
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "CallbackUndo", "Edit two committed sources"));
		FirstSource->Modify();
		SecondSource->Modify();
		FirstSource->EditingSafetyValues = { 71 };
		SecondSource->EditingSafetyValues = { 72 };
	}
	TestTrue(TEXT("Two-source transaction undoes"), GEditor->UndoTransaction());
	TestTrue(TEXT("Exactly one clean resync callback edits the still-pending session"), bEditedFirstSession != bEditedSecondSession);
	UMetaHumanCollectionSessionHandle* EditedSession = bEditedFirstSession ? FirstSession : SecondSession;
	TestTrue(TEXT("Callback-created staging changes expose a conflict"), EditedSession->HasUndoConflict());
	TestEqual(TEXT("Callback-created staging changes are not overwritten"), CastChecked<UMetaHumanCharacterTestPipeline>(EditedSession->GetStagedPipeline())->EditingSafetyValues[0], bEditedFirstSession ? 98 : 99);
	TestFalse(TEXT("Callback conflict Apply is rejected"), EditedSession->ApplyChanges());
	FirstSession->GetSession()->OnChangesApplied.Clear();
	SecondSession->GetSession()->OnChangesApplied.Clear();
	Subsystem->ReleaseCollectionSession(Collection, true);
	Subsystem->ReleaseCollectionSession(OtherCollection, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionAuthoringObjectsTransactionalTest,
	"MetaHuman.Creator.Collection.AuthoringObjectsTransactional",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionAuthoringObjectsTransactionalTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanTransactional_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* Session = OpenTestCollectionSession(Subsystem, Collection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	Session->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("TransactionalSlot"));
	Specs.AddSlot(SlotName);
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UStaticMesh::StaticClass());
	Pipeline->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);
	UStaticMesh* OriginalMesh = NewObject<UStaticMesh>(Package, TEXT("OriginalMesh"));
	UStaticMesh* EditedMesh = NewObject<UStaticMesh>(Package, TEXT("EditedMesh"));
	const FMetaHumanPaletteItemKey ItemKey = Session->AddPrincipalAsset(SlotName, FSoftObjectPath(OriginalMesh));
	FMetaHumanCharacterPaletteItem StagedItem;
	if (!TestTrue(TEXT("Transactional fixture adds an internal item"), Session->GetStagedCollection()->TryFindItem(ItemKey, StagedItem) && StagedItem.WardrobeItem && !StagedItem.WardrobeItem->IsExternal()))
	{
		return false;
	}
	UMetaHumanWardrobeItem* StagedWardrobeItem = StagedItem.WardrobeItem;
	TestTrue(TEXT("A staged Pipeline set from a class is transactional"), Pipeline->HasAnyFlags(RF_Transactional) && Pipeline->GetMutableEditorPipeline()->HasAnyFlags(RF_Transactional));
	TestTrue(TEXT("An internal Wardrobe Item created for a principal asset is transactional"), StagedWardrobeItem->HasAnyFlags(RF_Transactional));

	if (!TestTrue(TEXT("Transactional fixture applies"), Session->ApplyChanges()))
	{
		return false;
	}
	FMetaHumanCharacterPaletteItem CommittedItem;
	TestTrue(TEXT("The committed internal Wardrobe Item is transactional"), Collection->TryFindItem(ItemKey, CommittedItem) && CommittedItem.WardrobeItem && CommittedItem.WardrobeItem->HasAnyFlags(RF_Transactional));
	TestTrue(TEXT("The committed Pipeline is transactional"), Collection->GetMutablePipeline()->HasAnyFlags(RF_Transactional) && Collection->GetMutablePipeline()->GetMutableEditorPipeline()->HasAnyFlags(RF_Transactional));

	// Apply resyncs staging, so look the staged Wardrobe Item up again
	if (!TestTrue(TEXT("Staging still has the internal item after Apply"), Session->GetStagedCollection()->TryFindItem(ItemKey, StagedItem) && StagedItem.WardrobeItem))
	{
		return false;
	}
	StagedWardrobeItem = StagedItem.WardrobeItem;
	TestTrue(TEXT("The resynced staged Wardrobe Item is transactional"), StagedWardrobeItem->HasAnyFlags(RF_Transactional));
	UMetaHumanCharacterTestItemPipeline* ItemPipeline = NewObject<UMetaHumanCharacterTestItemPipeline>(StagedWardrobeItem);
	StagedWardrobeItem->SetPipeline(ItemPipeline);
	TestTrue(TEXT("A code-created item pipeline becomes transactional when assigned"), ItemPipeline->HasAnyFlags(RF_Transactional));

	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "InternalWardrobeItemUndo", "Edit internal Wardrobe Item"));
		StagedWardrobeItem->Modify();
		StagedWardrobeItem->PrincipalAsset = FSoftObjectPath(EditedMesh);
	}
	TestTrue(TEXT("Internal Wardrobe Item edit undoes"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo restores the internal Wardrobe Item"), StagedWardrobeItem->PrincipalAsset.ToSoftObjectPath(), FSoftObjectPath(OriginalMesh));
	TestTrue(TEXT("Internal Wardrobe Item edit redoes"), GEditor->RedoTransaction());
	TestEqual(TEXT("Redo reapplies the internal Wardrobe Item edit"), StagedWardrobeItem->PrincipalAsset.ToSoftObjectPath(), FSoftObjectPath(EditedMesh));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionHandleEditUndoTest,
	"MetaHuman.Creator.Collection.HandleEditUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionHandleEditUndoTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanHandleEditUndo_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* User = OpenTestCollectionSession(Subsystem, Collection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	User->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(User->GetStagedPipeline());
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("HandleUndoSlot"));
	Specs.AddSlot(SlotName);
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UStaticMesh::StaticClass());
	Pipeline->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);
	const FMetaHumanPaletteItemKey DeletedKey = User->AddPrincipalAsset(SlotName, FSoftObjectPath(NewObject<UStaticMesh>(Package, TEXT("DeletedMesh"))));
	// No Apply: the test pipeline's specification is set directly on staging and isn't committed
	UTEST_FALSE("Fixture adds the item the user deletes", DeletedKey.IsNull());
	const auto HasStagedItem = [User](const FMetaHumanPaletteItemKey& Key)
	{
		FMetaHumanCharacterPaletteItem Item;
		return User->GetStagedCollection()->TryFindItem(Key, Item);
	};

	// The reported workflow: the user deletes an item, then an agent adds one. Each is its own Undo step.
	TestTrue(TEXT("The user deletes an item"), User->RemoveItem(DeletedKey));
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> Agent(Subsystem->OpenCollectionSession(Collection, TEXT("Agent")));
	const FMetaHumanPaletteItemKey AddedKey = Agent->AddPrincipalAsset(SlotName, FSoftObjectPath(NewObject<UStaticMesh>(Package, TEXT("AddedMesh"))));
	UTEST_FALSE("The agent adds an item", AddedKey.IsNull());
	UTEST_TRUE("The agent's edit undoes", GEditor->UndoTransaction());
	TestFalse(TEXT("Undo removes only the agent's item"), HasStagedItem(AddedKey));
	TestFalse(TEXT("Undo of the agent's edit keeps the user's delete"), HasStagedItem(DeletedKey));
	TestEqual(TEXT("Undo forgets the agent's attribution"), Agent->GetChangeCount(), 0);
	TestTrue(TEXT("The user's delete is still unapplied"), User->HasUnappliedEdits());
	UTEST_TRUE("The user's delete undoes", GEditor->UndoTransaction());
	TestTrue(TEXT("The second Undo restores the deleted item"), HasStagedItem(DeletedKey));
	TestTrue(TEXT("The user's delete redoes"), GEditor->RedoTransaction());
	TestTrue(TEXT("The agent's edit redoes"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redo restores both edits"), HasStagedItem(AddedKey) && !HasStagedItem(DeletedKey));
	TestEqual(TEXT("Redo restores the agent's attribution"), Agent->GetChangeCount(), 1);

	// A refused edit adds no Undo step, so the next Undo still reverts the last real edit.
	const int32 UndoQueueLength = GEditor->Trans->GetQueueLength();
	TestTrue(TEXT("An add to an unknown slot is refused"), Agent->AddPrincipalAsset(TEXT("NoSuchSlot"), FSoftObjectPath(NewObject<UStaticMesh>(Package, TEXT("RefusedMesh")))).IsNull());
	TestEqual(TEXT("A refused add leaves no Undo step"), GEditor->Trans->GetQueueLength(), UndoQueueLength);

	// A caller transaction groups native handle edits and a direct staged write into one Undo step.
	const int32 ItemCountBeforeGroupedEdit = User->GetStagedCollection()->GetItems().Num();
	UMetaHumanCharacterTestPipeline* GroupedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(User->GetStagedPipeline());
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "GroupedNativeAgentEdit", "Grouped native agent edit"));
		Agent->AddPrincipalAsset(SlotName, FSoftObjectPath(NewObject<UStaticMesh>(Package, TEXT("NativeMeshA"))));
		Agent->AddPrincipalAsset(SlotName, FSoftObjectPath(NewObject<UStaticMesh>(Package, TEXT("NativeMeshB"))));
		GroupedPipeline->Modify();
		GroupedPipeline->EditingSafetyValues = { 7 };
		Agent->NotifyStagedCollectionModified();
	}
	TestEqual(TEXT("The grouped native handle edits add two items"), User->GetStagedCollection()->GetItems().Num(), ItemCountBeforeGroupedEdit + 2);
	TestTrue(TEXT("The grouped native handle transaction undoes"), GEditor->UndoTransaction());
	TestEqual(TEXT("One native Undo removes both added items"), User->GetStagedCollection()->GetItems().Num(), ItemCountBeforeGroupedEdit);
	TestTrue(TEXT("One native Undo reverts the grouped direct write"), GroupedPipeline->EditingSafetyValues != TArray<int32>({ 7 }));
	TestTrue(TEXT("Undoing the grouped edit keeps the earlier agent edit"), HasStagedItem(AddedKey));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionBuildValidationTransactedTest,
	"MetaHuman.Creator.Collection.BuildValidationTransacted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionBuildValidationTransactedTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanBuildValidation_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	UMetaHumanCharacterTestEditorPipeline* EditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline());
	FTestSpecPair Specs = MakeSpecPair();
	Specs.RuntimeSpec->BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Pipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	EditorPipeline->SetPersistentSpecification(Specs.EditorSpec);
	EditorPipeline->bEditDuringValidation = true;
	EditorPipeline->bGenerateTestAsset = true;
	UTEST_TRUE("The existing editor pipeline is transactional", EditorPipeline->HasAnyFlags(RF_Transactional));
	UTEST_FALSE("The existing editor pipeline has not been recorded", GEditor->Trans->IsObjectInTransactionBuffer(EditorPipeline));

	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "BuildValidation", "Build with authoring validation"));
		// Only validation records the pipeline, as when Crowd chooses its Target Skeleton during a build.
		Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Status)
		{
			BuildStatus = Status;
		}));
	}
	UTEST_TRUE("The Collection builds", BuildStatus == EMetaHumanBuildStatus::Succeeded);
	TestEqual(TEXT("Validation edits the existing pipeline"), EditorPipeline->EditingSafetyValue, 1);
	UTEST_TRUE("Validation records the editor pipeline", GEditor->Trans->IsObjectInTransactionBuffer(EditorPipeline));
	UMetaHumanCharacterTestGeneratedAsset* GeneratedAsset = UMetaHumanCharacterTestEditorPipeline::GetGeneratedTestAsset(Collection);
	UTEST_NOT_NULL("The build generates an asset", GeneratedAsset);
	TestTrue(TEXT("The generated asset is eligible for transaction recording"), GeneratedAsset->HasAnyFlags(RF_Transactional));
	TestFalse(TEXT("Build output is not recorded in the transaction buffer"), GEditor->Trans->IsObjectInTransactionBuffer(GeneratedAsset));

	UTEST_TRUE("The validation edit undoes", GEditor->UndoTransaction());
	TestEqual(TEXT("Undo restores authoring on the existing pipeline"), EditorPipeline->EditingSafetyValue, 0);
	TestTrue(TEXT("Undo does not replace the existing pipeline"), Collection->GetEditorPipeline() == EditorPipeline);
	UTEST_TRUE("The validation edit redoes", GEditor->RedoTransaction());
	TestEqual(TEXT("Redo restores validation's authoring edit"), EditorPipeline->EditingSafetyValue, 1);

	const int32 UndoQueueLength = GEditor->Trans->GetQueueLength();
	BuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Status)
	{
		BuildStatus = Status;
	}));
	TestTrue(TEXT("Validation also works without a caller transaction"), BuildStatus == EMetaHumanBuildStatus::Succeeded);
	TestEqual(TEXT("Untransacted validation still edits authoring"), EditorPipeline->EditingSafetyValue, 2);
	TestEqual(TEXT("Build does not create a transaction for the caller"), GEditor->Trans->GetQueueLength(), UndoQueueLength);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionItemRenameOverrideCollisionTest,
	"MetaHuman.Creator.Collection.ItemRenameOverrideCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionItemRenameOverrideCollisionTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanRenameCollision_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->bAutoBuildForPreview = false;
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* Session = OpenTestCollectionSession(Subsystem, Collection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	Session->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("Garment"));
	Specs.AddSlot(SlotName);
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UStaticMesh::StaticClass());
	Pipeline->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);
	UStaticMesh* Shirt = NewObject<UStaticMesh>(Package, TEXT("Shirt"));
	UStaticMesh* Jacket = NewObject<UStaticMesh>(Package, TEXT("Jacket"));
	const FMetaHumanPaletteItemKey ShirtA = Session->AddPrincipalAsset(SlotName, FSoftObjectPath(Shirt));
	const FMetaHumanPaletteItemKey ShirtB = Session->AddPrincipalAsset(SlotName, FSoftObjectPath(Shirt));
	const FMetaHumanPaletteItemKey JacketKey = Session->AddPrincipalAsset(SlotName, FSoftObjectPath(Jacket));
	UTEST_FALSE("The first shirt is added", ShirtA.IsNull());
	UTEST_FALSE("The second shirt is added", ShirtB.IsNull());
	UTEST_FALSE("The jacket is added", JacketKey.IsNull());
	UTEST_TRUE("The shirts have different Variations", ShirtA != ShirtB && ShirtA.ReferencesSameAsset(ShirtB));
	FInstancedPropertyBag SourceParameters;
	SourceParameters.AddProperty(TEXT("Count"), EPropertyBagPropertyType::Int32);
	UTEST_TRUE("Source parameters are initialized", SourceParameters.SetValueInt32(TEXT("Count"), 19) == EPropertyBagResult::Success);
	FInstancedPropertyBag DestinationParameters = SourceParameters;
	DestinationParameters.AddProperty(TEXT("Scale"), EPropertyBagPropertyType::Float);
	UTEST_TRUE("Destination parameters are initialized", DestinationParameters.SetValueInt32(TEXT("Count"), 42) == EPropertyBagResult::Success
		&& DestinationParameters.SetValueFloat(TEXT("Scale"), 2.0f) == EPropertyBagResult::Success);
	UTEST_TRUE("The first shirt's overrides are authored", Session->SetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtA), SourceParameters));
	UTEST_TRUE("The second shirt's overrides are authored", Session->SetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtB), DestinationParameters));
	UTEST_TRUE("Unrelated jacket overrides are authored", Session->SetInstanceParameterOverrides(FMetaHumanPaletteItemPath(JacketKey), DestinationParameters));
	UMetaHumanCollection* StagedCollection = Session->GetStagedCollection();
	UMetaHumanInstance* StagedInstance = Session->GetStagedInstance();
	FMetaHumanCharacterPaletteItem ShirtItemA;
	FMetaHumanCharacterPaletteItem ShirtItemB;
	FMetaHumanCharacterPaletteItem JacketItem;
	UTEST_TRUE("The first shirt can be read", StagedCollection->TryFindItem(ShirtA, ShirtItemA));
	UTEST_TRUE("The second shirt can be read", StagedCollection->TryFindItem(ShirtB, ShirtItemB));
	UTEST_TRUE("The jacket can be read", StagedCollection->TryFindItem(JacketKey, JacketItem));

	// Replacing B's asset frees its old key but leaves its historical overrides on the Instance.
	ShirtItemB.WardrobeItem = JacketItem.WardrobeItem;
	UTEST_TRUE("The second shirt is replaced by a jacket", Session->UpdateItem(ShirtB, ShirtItemB));
	UTEST_FALSE("The old destination key is no longer an item", StagedCollection->ContainsItem(ShirtB));
	UTEST_TRUE("The old destination overrides remain", StagedInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtB)).IsValid());
	ShirtItemA.Variation = ShirtB.Variation;
	UTEST_TRUE("The first shirt can be renamed to the freed key", Session->UpdateItem(ShirtA, ShirtItemA));
	const FInstancedPropertyBag RenamedParameters = StagedInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtB));
	const auto RenamedCount = RenamedParameters.GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("The renamed item's override wins"), RenamedCount.HasValue() && RenamedCount.GetValue() == 19);
	TestNull(TEXT("The destination bag is replaced, not merged"), RenamedParameters.FindPropertyDescByName(TEXT("Scale")));
	TestFalse(TEXT("The old source override path is removed"), StagedInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtA)).IsValid());
	const auto UnrelatedCount = StagedInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(JacketKey)).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Unrelated overrides are preserved"), UnrelatedCount.HasValue() && UnrelatedCount.GetValue() == 42);
	TestFalse(TEXT("Renaming does not require a preview build"), StagedCollection->IsBuilt());

	UTEST_TRUE("The rename undoes in one step", GEditor->UndoTransaction());
	TestTrue(TEXT("Undo restores the old item key"), StagedCollection->ContainsItem(ShirtA) && !StagedCollection->ContainsItem(ShirtB));
	const auto RestoredSourceCount = StagedInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtA)).GetValueInt32(TEXT("Count"));
	const FInstancedPropertyBag RestoredDestination = StagedInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtB));
	const auto RestoredDestinationCount = RestoredDestination.GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Undo restores the source bag"), RestoredSourceCount.HasValue() && RestoredSourceCount.GetValue() == 19);
	TestTrue(TEXT("Undo restores the overwritten destination bag"), RestoredDestinationCount.HasValue() && RestoredDestinationCount.GetValue() == 42
		&& RestoredDestination.FindPropertyDescByName(TEXT("Scale")));
	UTEST_TRUE("The rename redoes", GEditor->RedoTransaction());
	const FInstancedPropertyBag RedoneParameters = StagedInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ShirtB));
	const auto RedoneCount = RedoneParameters.GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Redo reapplies the renamed item's entire bag"), RedoneCount.HasValue() && RedoneCount.GetValue() == 19
		&& !RedoneParameters.FindPropertyDescByName(TEXT("Scale")) && StagedCollection->ContainsItem(ShirtB) && !StagedCollection->ContainsItem(ShirtA));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionBuildCallbacksTransactedTest,
	"MetaHuman.Creator.Collection.BuildCallbacksTransacted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionBuildCallbacksTransactedTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanBuildCallbacks_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	Pipeline->bGenerateTestAssembly = true;
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("A"));
	FMetaHumanCharacterPipelineSlot& Slot = Specs.AddSlot(SlotName);
	Slot.BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Slot.AssemblyOutputStruct = FMetaHumanCharacterTestItemAssemblyOutput::StaticStruct();
	Specs.RuntimeSpec->BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Specs.RuntimeSpec->AssemblyOutputStruct = FMetaHumanCharacterTestAssemblyOutput::StaticStruct();
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UDataAsset::StaticClass());
	Pipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline())->SetPersistentSpecification(Specs.EditorSpec);
	FMetaHumanPaletteItemKey ItemKey;
	UTEST_TRUE("Fixture accepts an item", Collection->TryAddItemFromPrincipalAsset(SlotName, NewObject<UMetaHumanCharacterTestGeneratedAsset>(Package, TEXT("Principal")), ItemKey));
	UMetaHumanInstance* Instance = Collection->GetMutableDefaultInstance();
	Instance->SetSingleSlotSelection(SlotName, ItemKey);

	// Each callback records an edit to its own marker, standing in for e.g. the Items view selecting an added item.
	const auto MakeMarker = [Package](const TCHAR* Name)
	{
		UMetaHumanCollection* Marker = NewObject<UMetaHumanCollection>(Package, Name, RF_Transactional);
		Marker->bAutoBuildForPreview = false;
		return Marker;
	};
	const auto EditMarker = [](UMetaHumanCollection* Marker)
	{
		Marker->Modify();
		Marker->bAutoBuildForPreview = true;
	};
	UMetaHumanCollection* OnCompleteMarker = MakeMarker(TEXT("OnCompleteMarker"));
	UMetaHumanCollection* OnBuiltMarker = MakeMarker(TEXT("OnBuiltMarker"));
	UMetaHumanCollection* OnAssembledMarker = MakeMarker(TEXT("OnAssembledMarker"));
	const FDelegateHandle BuiltHandle = Collection->OnCollectionBuilt.AddLambda([&EditMarker, OnBuiltMarker]()
	{
		EditMarker(OnBuiltMarker);
	});
	ON_SCOPE_EXIT
	{
		Collection->OnCollectionBuilt.Remove(BuiltHandle);
	};

	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	EMetaHumanCharacterAssemblyResult AssemblyResult = EMetaHumanCharacterAssemblyResult::Failed;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "BuildCallbacks", "Build with callbacks"));
		Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus, &EditMarker, OnCompleteMarker](EMetaHumanBuildStatus Status)
		{
			BuildStatus = Status;
			EditMarker(OnCompleteMarker);
		}));
		Instance->Assemble(FMetaHumanCharacterAssembledNative::CreateLambda([&AssemblyResult, &EditMarker, OnAssembledMarker](EMetaHumanCharacterAssemblyResult Result)
		{
			AssemblyResult = Result;
			EditMarker(OnAssembledMarker);
		}));
	}
	UTEST_TRUE("Fixture builds", BuildStatus == EMetaHumanBuildStatus::Succeeded);
	UTEST_TRUE("Fixture assembles", AssemblyResult == EMetaHumanCharacterAssemblyResult::Succeeded);
	TestTrue(TEXT("Callbacks edited their markers"), OnCompleteMarker->bAutoBuildForPreview && OnBuiltMarker->bAutoBuildForPreview && OnAssembledMarker->bAutoBuildForPreview);

	UTEST_TRUE("The caller's transaction undoes", GEditor->UndoTransaction());
	TestFalse(TEXT("Undo reverts the build completion callback's edit"), OnCompleteMarker->bAutoBuildForPreview);
	TestFalse(TEXT("Undo reverts the OnCollectionBuilt listener's edit"), OnBuiltMarker->bAutoBuildForPreview);
	TestFalse(TEXT("Undo reverts the assembly completion callback's edit"), OnAssembledMarker->bAutoBuildForPreview);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanParameterSetterReentrantResolutionTest,
	"MetaHuman.Creator.Collection.ParameterSetterReentrantResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanParameterSetterReentrantResolutionTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanParameterCallback_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	UMetaHumanCharacterTestEditorPipeline* EditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline());
	Pipeline->bGenerateTestAssembly = true;
	FTestSpecPair Specs = MakeSpecPair();
	Specs.RuntimeSpec->BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Specs.RuntimeSpec->AssemblyOutputStruct = FMetaHumanCharacterTestAssemblyOutput::StaticStruct();
	Pipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	EditorPipeline->SetPersistentSpecification(Specs.EditorSpec);
	EditorPipeline->bGenerateTestParameters = true;
	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Status)
	{
		BuildStatus = Status;
	}));
	if (!TestTrue(TEXT("The production parameter setter fixture builds"), BuildStatus == EMetaHumanBuildStatus::Succeeded))
	{
		return false;
	}

	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanInstance* StandaloneInstance = NewObject<UMetaHumanInstance>(Package, TEXT("StandaloneInstance"), RF_Public | RF_Standalone);
	StandaloneInstance->SetMetaHumanCollection(Collection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
		Subsystem->ReleaseInstanceSession(StandaloneInstance, true);
	};

	const FMetaHumanPaletteItemPath CollectionPath;

	{
		TStrongObjectPtr<UMetaHumanCollectionSessionHandle> Handle(Subsystem->OpenCollectionSession(Collection, TEXT("ParameterSetterCollection")));
		if (!TestNotNull(TEXT("The Collection script handle opens"), Handle.Get()))
		{
			return false;
		}
		TStrongObjectPtr<UMetaHumanCollectionEditingSession> RetainedSession(Handle->GetSession());
		int32 NotificationCount = 0;
		bool bDiscardSucceeded = false;
		const FDelegateHandle Listener = RetainedSession->OnSessionChanged.AddLambda([&NotificationCount, &bDiscardSucceeded, HandlePtr = Handle.Get()]
		{
			++NotificationCount;
			if (NotificationCount == 1)
			{
				bDiscardSucceeded = HandlePtr->DiscardChanges(true);
			}
		});
		ON_SCOPE_EXIT
		{
			RetainedSession->OnSessionChanged.Remove(Listener);
		};

		TArray<FMetaHumanCharacterInstanceParameter> Parameters = Handle->GetCommittedInstanceParameters(CollectionPath);
		FMetaHumanCharacterInstanceParameter* ScaleParameter = Parameters.FindByPredicate([](const FMetaHumanCharacterInstanceParameter& Parameter)
		{
			return Parameter.Name == TEXT("Scale");
		});
		if (!TestNotNull(TEXT("The Collection handle returns its bound declared Scale parameter"), ScaleParameter))
		{
			return false;
		}
		TestTrue(TEXT("The Collection parameter routes edits back through its script handle"), ScaleParameter->EditRoute.Get() == Handle.Get());
		TestTrue(TEXT("The bound Scale setter succeeds while its synchronous listener discards the session"),
			UMetaHumanCharacterInstanceParameterBlueprintLibrary::SetFloatInstanceParameter(*ScaleParameter, 0.75f));
		TestEqual(TEXT("The Collection parameter edit notifies once"), NotificationCount, 1);
		TestTrue(TEXT("The synchronous Collection discard succeeds"), bDiscardSucceeded);
		TestFalse(TEXT("The Collection setter's handle is closed before it returns"), Handle->IsOpen());
		TestFalse(TEXT("Discard leaves no Collection parameter override committed"), Collection->GetMutableDefaultInstance()->GetInstanceParameterOverrides(CollectionPath).IsValid());
	}

	{
		TStrongObjectPtr<UMetaHumanInstanceSessionHandle> Handle(Subsystem->OpenInstanceSession(StandaloneInstance, TEXT("ParameterSetterStandalone")));
		if (!TestNotNull(TEXT("The standalone Instance script handle opens"), Handle.Get()))
		{
			return false;
		}
		TStrongObjectPtr<UMetaHumanInstanceEditingSession> RetainedSession(Handle->GetSession());
		int32 NotificationCount = 0;
		bool bDiscardSucceeded = false;
		const FDelegateHandle Listener = RetainedSession->OnSessionChanged.AddLambda([&NotificationCount, &bDiscardSucceeded, HandlePtr = Handle.Get()]
		{
			++NotificationCount;
			if (NotificationCount == 1)
			{
				bDiscardSucceeded = HandlePtr->DiscardChanges(true);
			}
		});
		ON_SCOPE_EXIT
		{
			RetainedSession->OnSessionChanged.Remove(Listener);
		};

		TArray<FMetaHumanCharacterInstanceParameter> Parameters = Handle->GetInstanceParameters(CollectionPath);
		FMetaHumanCharacterInstanceParameter* ScaleParameter = Parameters.FindByPredicate([](const FMetaHumanCharacterInstanceParameter& Parameter)
		{
			return Parameter.Name == TEXT("Scale");
		});
		if (!TestNotNull(TEXT("The standalone handle returns its bound declared Scale parameter"), ScaleParameter))
		{
			return false;
		}
		TestTrue(TEXT("The standalone parameter routes edits back through its script handle"), ScaleParameter->EditRoute.Get() == Handle.Get());
		TestTrue(TEXT("The bound Scale setter succeeds while its synchronous listener discards the standalone session"),
			UMetaHumanCharacterInstanceParameterBlueprintLibrary::SetFloatInstanceParameter(*ScaleParameter, 0.75f));
		TestEqual(TEXT("The standalone parameter edit notifies once"), NotificationCount, 1);
		TestTrue(TEXT("The synchronous standalone discard succeeds"), bDiscardSucceeded);
		TestFalse(TEXT("The standalone setter's handle is closed before it returns"), Handle->IsOpen());
		TestFalse(TEXT("Discard leaves no standalone Instance parameter override committed"), StandaloneInstance->GetInstanceParameterOverrides(CollectionPath).IsValid());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanPropertyDispatchRegistryMutationTest,
	"MetaHuman.Creator.Collection.PropertyDispatchRegistryMutation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanPropertyDispatchRegistryMutationTest::RunTest(const FString& InParams)
{
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	UMetaHumanCollectionFactory* CollectionFactory = NewObject<UMetaHumanCollectionFactory>();
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanPropertyDispatch_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(CollectionFactory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	TArray<UMetaHumanCollection*> NewCollections;
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
		for (UMetaHumanCollection* NewCollection : NewCollections)
		{
			Subsystem->ReleaseCollectionSession(NewCollection, true);
		}
	};

	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> CollectionHandle(Subsystem->OpenCollectionSession(Collection, TEXT("PropertyDispatchCollection")));
	if (!TestNotNull(TEXT("The Collection property-dispatch handle opens"), CollectionHandle.Get()))
	{
		return false;
	}
	TStrongObjectPtr<UMetaHumanCollectionEditingSession> RetainedCollectionSession(CollectionHandle->GetSession());
	UMetaHumanCharacterTestEditorPipeline* StagedEditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(CollectionHandle->GetStagedPipeline()->GetMutableEditorPipeline());
	TSharedPtr<ISinglePropertyView> CollectionPropertyView = PropertyEditor.CreateSingleProperty(
		StagedEditorPipeline, GET_MEMBER_NAME_CHECKED(UMetaHumanCharacterTestEditorPipeline, EditingSafetyValue), FSinglePropertyParams());
	if (!TestTrue(TEXT("The staged Pipeline's real single-property view is valid"), CollectionPropertyView.IsValid() && CollectionPropertyView->HasValidProperty()))
	{
		return false;
	}
	TSharedPtr<IPropertyHandle> CollectionProperty = CollectionPropertyView->GetPropertyHandle();
	if (!TestTrue(TEXT("The staged Pipeline exposes its real property handle"), CollectionProperty.IsValid()))
	{
		return false;
	}

	UMetaHumanCollection* AddedCollections[2] = {};
	UMetaHumanCollectionSessionHandle* AddedCollectionHandles[2] = {};
	int32 CollectionNotifications = 0;
	bool bCollectionDiscardSucceeded = false;
	const FDelegateHandle CollectionListener = RetainedCollectionSession->OnSessionChanged.AddLambda([&]()
	{
		++CollectionNotifications;
		if (CollectionNotifications != 1)
		{
			return;
		}
		bCollectionDiscardSucceeded = CollectionHandle->DiscardChanges(true);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(AddedCollections); ++Index)
		{
			UPackage* AddedPackage = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanPropertyDispatchAddedCollection_%s_%d"), *FGuid::NewGuid().ToString(EGuidFormats::Digits), Index));
			AddedCollections[Index] = CastChecked<UMetaHumanCollection>(CollectionFactory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), AddedPackage, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
			AddedCollectionHandles[Index] = Subsystem->OpenCollectionSession(AddedCollections[Index], FString::Printf(TEXT("PropertyDispatchAddedCollection%d"), Index));
			NewCollections.Add(AddedCollections[Index]);
		}
	});
	const int32 CollectionSessionCountBeforeEdit = Subsystem->GetActiveCollectionSessions().Num();
	const FPropertyAccess::Result CollectionEditResult = CollectionProperty->SetValue(17);
	RetainedCollectionSession->OnSessionChanged.Remove(CollectionListener);
	TestTrue(TEXT("A real Details property edit succeeds while its callback removes the active Collection session"), CollectionEditResult == FPropertyAccess::Success);
	TestEqual(TEXT("The Collection property dispatch reaches its one-shot listener"), CollectionNotifications, 1);
	TestTrue(TEXT("The Collection callback resolves the last script handle"), bCollectionDiscardSucceeded && !CollectionHandle->IsOpen());
	TestNull(TEXT("Resolving the callback's last handle removes the original Collection session"), Subsystem->FindCollectionSession(Collection));
	// Test the handles for null in the same expression as the dereferences. Static analysis can't see that a flag
	// set inside the callback implies the handles are valid (C6011).
	TestTrue(TEXT("The callback opens two replacement Collection sessions"), AddedCollectionHandles[0] != nullptr && AddedCollectionHandles[1] != nullptr
		&& Subsystem->FindCollectionSession(AddedCollections[0]) == AddedCollectionHandles[0]->GetSession()
		&& Subsystem->FindCollectionSession(AddedCollections[1]) == AddedCollectionHandles[1]->GetSession());
	TestEqual(TEXT("The Collection registry reflects both callback additions after removing one entry"),
		Subsystem->GetActiveCollectionSessions().Num(), CollectionSessionCountBeforeEdit + 1);

	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("StandaloneInstance"), RF_Public | RF_Standalone);
	Instance->SetMetaHumanCollection(Collection);
	TArray<UMetaHumanInstance*> NewInstances;
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseInstanceSession(Instance, true);
		for (UMetaHumanInstance* NewInstance : NewInstances)
		{
			Subsystem->ReleaseInstanceSession(NewInstance, true);
		}
	};
	TStrongObjectPtr<UMetaHumanInstanceSessionHandle> InstanceHandle(Subsystem->OpenInstanceSession(Instance, TEXT("PropertyDispatchInstance")));
	if (!TestNotNull(TEXT("The standalone Instance property-dispatch handle opens"), InstanceHandle.Get()))
	{
		return false;
	}
	TStrongObjectPtr<UMetaHumanInstanceEditingSession> RetainedInstanceSession(InstanceHandle->GetSession());
	TSharedPtr<ISinglePropertyView> InstancePropertyView = PropertyEditor.CreateSingleProperty(
		InstanceHandle->GetStagedInstance(), TEXT("ShouldCookAsAssembled"), FSinglePropertyParams());
	if (!TestTrue(TEXT("The staged Instance's real single-property view is valid"), InstancePropertyView.IsValid() && InstancePropertyView->HasValidProperty()))
	{
		return false;
	}
	TSharedPtr<IPropertyHandle> InstanceProperty = InstancePropertyView->GetPropertyHandle();
	if (!TestTrue(TEXT("The staged Instance exposes its real property handle"), InstanceProperty.IsValid()))
	{
		return false;
	}

	UMetaHumanInstance* AddedInstances[2] = {};
	UMetaHumanInstanceSessionHandle* AddedInstanceHandles[2] = {};
	int32 InstanceNotifications = 0;
	bool bInstanceDiscardSucceeded = false;
	const FDelegateHandle InstanceListener = RetainedInstanceSession->OnSessionChanged.AddLambda([&]()
	{
		++InstanceNotifications;
		if (InstanceNotifications != 1)
		{
			return;
		}
		bInstanceDiscardSucceeded = InstanceHandle->DiscardChanges(true);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(AddedInstances); ++Index)
		{
			UPackage* AddedPackage = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanPropertyDispatchAddedInstance_%s_%d"), *FGuid::NewGuid().ToString(EGuidFormats::Digits), Index));
			AddedInstances[Index] = NewObject<UMetaHumanInstance>(AddedPackage, TEXT("Instance"), RF_Public | RF_Standalone);
			AddedInstances[Index]->SetMetaHumanCollection(Collection);
			AddedInstanceHandles[Index] = Subsystem->OpenInstanceSession(AddedInstances[Index], FString::Printf(TEXT("PropertyDispatchAddedInstance%d"), Index));
			NewInstances.Add(AddedInstances[Index]);
		}
	});
	const int32 InstanceSessionCountBeforeEdit = Subsystem->GetActiveInstanceSessions().Num();
	const FPropertyAccess::Result InstanceEditResult = InstanceProperty->SetValue(static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	RetainedInstanceSession->OnSessionChanged.Remove(InstanceListener);
	TestTrue(TEXT("A real Details property edit succeeds while its callback removes the active standalone session"), InstanceEditResult == FPropertyAccess::Success);
	TestEqual(TEXT("The standalone property dispatch reaches its one-shot listener"), InstanceNotifications, 1);
	TestTrue(TEXT("The standalone callback resolves the last script handle"), bInstanceDiscardSucceeded && !InstanceHandle->IsOpen());
	TestNull(TEXT("Resolving the callback's last handle removes the original standalone session"), Subsystem->FindInstanceSession(Instance));
	TestTrue(TEXT("The callback opens two replacement standalone sessions"), AddedInstanceHandles[0] != nullptr && AddedInstanceHandles[1] != nullptr
		&& Subsystem->FindInstanceSession(AddedInstances[0]) == AddedInstanceHandles[0]->GetSession()
		&& Subsystem->FindInstanceSession(AddedInstances[1]) == AddedInstanceHandles[1]->GetSession());
	TestEqual(TEXT("The standalone registry reflects both callback additions after removing one entry"),
		Subsystem->GetActiveInstanceSessions().Num(), InstanceSessionCountBeforeEdit + 1);
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanSessionParameterRoutingTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.SessionParameterRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanSessionParameterRoutingTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanParameterRouting_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	Pipeline->bGenerateTestAssembly = true;
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("A"));
	FMetaHumanCharacterPipelineSlot& Slot = Specs.AddSlot(SlotName);
	Slot.BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Slot.AssemblyOutputStruct = FMetaHumanCharacterTestItemAssemblyOutput::StaticStruct();
	Slot.AssemblyOutputMapping.Method = EMetaHumanAssemblyOutputMappingMethod::ArrayProperty;
	Slot.AssemblyOutputMapping.PipelineOutputPropertyName = GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterTestAssemblyOutput, Items);
	Specs.RuntimeSpec->BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Specs.RuntimeSpec->AssemblyOutputStruct = FMetaHumanCharacterTestAssemblyOutput::StaticStruct();
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
	Pipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	UMetaHumanCharacterTestEditorPipeline* EditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline());
	EditorPipeline->SetPersistentSpecification(Specs.EditorSpec);
	EditorPipeline->bGenerateTestParameters = true;

	UMetaHumanWardrobeItem* WardrobeItem = NewObject<UMetaHumanWardrobeItem>(Collection);
	WardrobeItem->PrincipalAsset = FSoftObjectPath(NewObject<USkeletalMesh>(Package, TEXT("Principal")));
	WardrobeItem->SetPipeline(NewObject<UMetaHumanCharacterTestItemPipeline>(WardrobeItem));
	FMetaHumanCharacterPaletteItem Item;
	Item.WardrobeItem = WardrobeItem;
	Item.SlotName = SlotName;
	UTEST_TRUE("Fixture accepts an item", Collection->TryAddItem(Item));
	// A second item in the same single-selection slot, for selection refusals
	UMetaHumanWardrobeItem* SecondWardrobeItem = NewObject<UMetaHumanWardrobeItem>(Collection);
	SecondWardrobeItem->PrincipalAsset = FSoftObjectPath(NewObject<USkeletalMesh>(Package, TEXT("SecondPrincipal")));
	SecondWardrobeItem->SetPipeline(NewObject<UMetaHumanCharacterTestItemPipeline>(SecondWardrobeItem));
	FMetaHumanCharacterPaletteItem SecondItem;
	SecondItem.WardrobeItem = SecondWardrobeItem;
	SecondItem.SlotName = SlotName;
	UTEST_TRUE("Fixture accepts a second item in the same slot", Collection->TryAddItem(SecondItem));
	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Status)
	{
		BuildStatus = Status;
	}));
	UTEST_TRUE("Fixture builds", BuildStatus == EMetaHumanBuildStatus::Succeeded);

	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone | RF_Transactional);
	Instance->SetMetaHumanCollection(Collection);
	Instance->SetSingleSlotSelection(SlotName, Item.GetItemKey());
	const FMetaHumanPaletteItemPath ItemPath(Item.GetItemKey());
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseInstanceSession(Instance, true);
		Subsystem->ReleaseCollectionSession(Collection, true);
	};

	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	FPythonCommandEx PythonCommand;
	PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	PythonCommand.Command = FString::Printf(TEXT(
		"import unreal\n"
		"def expect_error(call, expected):\n"
		"    try:\n"
		"        call()\n"
		"    except Exception as error:\n"
		"        assert expected in str(error), str(error)\n"
		"        return\n"
		"    raise AssertionError('expected an error containing ' + expected)\n"
		"def find(parameters, name):\n"
		"    return [p for p in parameters if p.get_editor_property('name') == name][0]\n"
		"def get_float(parameter):\n"
		"    result = parameter.get_float()\n"
		"    return result[1] if isinstance(result, tuple) else result\n"
		"instance = unreal.load_object(None, '%s')\n"
		"path = instance.get_slot_selections()[0].get_selected_item_path()\n"
		"committed_scale = find(instance.get_instance_parameters(path), 'Scale')\n"
		"assert get_float(committed_scale) == 0.25, 'reading committed parameters stays allowed'\n"
		"expect_error(lambda: committed_scale.set_float(0.5), 'is an asset')\n"
		"handle = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_instance_session(instance, 'PythonTest')\n"
		"staged = handle.get_staged_instance()\n"
		"expect_error(lambda: find(staged.get_instance_parameters(path), 'Scale').set_float(0.5), 'staged copy')\n"
		"assert not handle.has_unapplied_edits(), 'refused parameter edits must not dirty the session'\n"
		"scale = find(handle.get_instance_parameters(path), 'Scale')\n"
		"assert scale.set_float(0.5)\n"
		"assert handle.has_unapplied_edits() and handle.get_change_count() == 1\n"
		"assert get_float(find(handle.get_instance_parameters(path), 'Scale')) == 0.5\n"
		"assert get_float(committed_scale) == 0.25, 'the committed Instance is untouched before Apply'\n"
		"import re\n"
		"collection = unreal.load_object(None, '%s')\n"
		"selected = instance.get_slot_selections()[0].get_editor_property('selected_item')\n"
		"other = [key for key in collection.get_all_item_keys() if key != selected][0]\n"
		"def with_missing_variation(value, result):\n"
		"    assert result.import_text(re.sub(r'Variation=(\"[^\"]*\"|[^,)]*)', 'Variation=\"PythonMissing\"', value.export_text()))\n"
		"    return result\n"
		"missing = with_missing_variation(selected, unreal.MetaHumanPaletteItemKey())\n"
		"assert missing != selected and missing != other\n"
		"missing_path = with_missing_variation(path, unreal.MetaHumanPaletteItemPath())\n"
		"assert missing_path != path\n"
		"def selection_of(slot, key, parent=None):\n"
		"    result = unreal.MetaHumanPipelineSlotSelection()\n"
		"    result.set_editor_properties({'slot_name': slot, 'selected_item': key})\n"
		"    if parent is not None:\n"
		"        result.set_editor_property('parent_item_path', parent)\n"
		"    return result\n"
		"expect_error(lambda: handle.set_slot_selection(selection_of('A', selected, missing_path)), \"parent item path doesn't resolve\")\n"
		"expect_error(lambda: handle.set_slot_selection(selection_of('Missing', selected)), \"slot doesn't exist\")\n"
		"expect_error(lambda: handle.set_slot_selection(selection_of('A', missing)), \"doesn't exist in the staged Collection\")\n"
		"expect_error(lambda: handle.add_slot_selection(selection_of('A', unreal.MetaHumanPaletteItemKey())), 'item key is required')\n"
		"expect_error(lambda: handle.add_slot_selection(selection_of('A', other)), 'only one selection')\n"
		"expect_error(lambda: handle.set_instance_parameter_overrides(path, unreal.InstancedPropertyBag()), 'no parameters')\n"
		"expect_error(lambda: handle.set_instance_parameter_overrides(missing_path, staged.get_instance_parameter_overrides(path)), \"doesn't resolve to an item\")\n"
		"assert handle.get_change_count() == 1, 'refused edits are not attributed'\n"
		"assert handle.apply_changes()\n"
		"expect_error(lambda: scale.set_float(0.75), 'applied')\n"
		"expect_error(lambda: scale.get_float(), 'applied')\n"
		), *Instance->GetPathName(), *Collection->GetPathName());
	if (!TestTrue(TEXT("Python edits parameters only through a session handle"), Python->ExecPythonCommandEx(PythonCommand)))
	{
		AddError(PythonCommand.CommandResult);
		return false;
	}

	const FInstancedPropertyBag Overrides = Instance->GetInstanceParameterOverrides(ItemPath);
	const TValueOrError<float, EPropertyBagResult> CommittedScale = Overrides.GetValueFloat(TEXT("Scale"));
	TestTrue(TEXT("Apply commits the handle-routed parameter"), CommittedScale.HasValue() && CommittedScale.GetValue() == 0.5f);
	TestNull(TEXT("A handle-routed Set overrides only its own parameter"), Overrides.FindPropertyDescByName(TEXT("Count")));

	// A Collection session's staging isn't built until build_preview, so its parameters come from the committed build
	const FString ParameterHelpers = TEXT(
		"import unreal, warnings\n"
		"def expect_error(call, expected):\n"
		"    try:\n"
		"        call()\n"
		"    except Exception as error:\n"
		"        assert expected in str(error), str(error)\n"
		"        return\n"
		"    raise AssertionError('expected an error containing ' + expected)\n"
		"def find(parameters, name):\n"
		"    return [p for p in parameters if p.get_editor_property('name') == name][0]\n"
		"def get_float(parameter):\n"
		"    result = parameter.get_float()\n"
		"    return result[1] if isinstance(result, tuple) else result\n"
		"def set_and_collect_warnings(parameter, value):\n"
		"    with warnings.catch_warnings(record=True) as caught:\n"
		"        warnings.simplefilter('always')\n"
		"        assert parameter.set_float(value)\n"
		"    return [str(warning.message) for warning in caught]\n");
	FPythonCommandEx UnbuiltCommand;
	UnbuiltCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	UnbuiltCommand.Command = ParameterHelpers + FString::Printf(TEXT(
		"collection = unreal.load_object(None, '%s')\n"
		"path = unreal.load_object(None, '%s').get_slot_selections()[0].get_selected_item_path()\n"
		"handle = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_collection_session(collection, 'PythonTest')\n"
		"expect_error(lambda: handle.get_instance_parameters(path), 'get_committed_instance_parameters')\n"
		"scale = find(handle.get_committed_instance_parameters(path), 'Scale')\n"
		"expect_error(lambda: scale.get_float(), 'unknown')\n"
		"caught = set_and_collect_warnings(scale, 0.5)\n"
		"assert not caught, caught\n"
		"assert get_float(scale) == 0.5, 'a staged override is readable without a build'\n"
		"assert handle.get_change_count() == 1\n"
		), *Collection->GetPathName(), *Instance->GetPathName());
	if (!TestTrue(TEXT("Python sets a declared parameter on unbuilt staging using the committed declarations"), Python->ExecPythonCommandEx(UnbuiltCommand)))
	{
		AddError(UnbuiltCommand.CommandResult);
		return false;
	}

	// Stop the staged build declaring parameters, so the committed declarations no longer match staging
	UMetaHumanCollectionEditingSession* CollectionSession = Subsystem->FindCollectionSession(Collection);
	UTEST_NOT_NULL("The Python handle's session exists", CollectionSession);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(CollectionSession->GetStagedPipeline()->GetMutableEditorPipeline())->bGenerateTestParameters = false;
	FPythonCommandEx BuiltCommand;
	BuiltCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	BuiltCommand.Command = ParameterHelpers + FString::Printf(TEXT(
		"collection = unreal.load_object(None, '%s')\n"
		"path = unreal.load_object(None, '%s').get_slot_selections()[0].get_selected_item_path()\n"
		"handle = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_collection_session(collection, 'PythonTest')\n"
		"committed_scale = find(handle.get_committed_instance_parameters(path), 'Scale')\n"
		"assert handle.build_preview()\n"
		"assert len(handle.get_instance_parameters(path)) == 0, 'the staged build declares no parameters'\n"
		"assert handle.clear_instance_parameter_overrides(path)\n"
		"expect_error(lambda: committed_scale.get_float(), \"isn't declared for item\")\n"
		"caught = set_and_collect_warnings(committed_scale, 0.75)\n"
		"assert len(caught) == 1 and 'the staged build' in caught[0], caught\n"
		"assert get_float(committed_scale) == 0.75, 'an undeclared override is still stored'\n"
		), *Collection->GetPathName(), *Instance->GetPathName());
	if (!TestTrue(TEXT("Python builds the preview and is warned about an undeclared parameter"), Python->ExecPythonCommandEx(BuiltCommand)))
	{
		AddError(BuiltCommand.CommandResult);
		return false;
	}
	TestTrue(TEXT("build_preview builds the staged Collection"), CollectionSession->GetStagedCollection()->IsBuilt());
	TestTrue(TEXT("build_preview leaves the session's edits unapplied"), CollectionSession->HasUnappliedEdits());
	const FMetaHumanPipelineBuiltData* CommittedItemBuiltData = Collection->GetBuiltData().PaletteBuiltData.ItemBuiltData.View().Find(ItemPath);
	TestTrue(TEXT("build_preview leaves the committed Collection's build alone"), CommittedItemBuiltData && CommittedItemBuiltData->AssemblyParameters.IsValid());

	// build_preview refuses while an Apply is building the committed Collection
	const FString CollectionPathLiteral = FString::Printf(TEXT("collection = unreal.load_object(None, '%s')\n"), *Collection->GetPathName());
	UMetaHumanCollectionSessionHandle* TestHandle = OpenTestCollectionSession(Subsystem, Collection);
	const auto EditStagedPipeline = [TestHandle](int32 Value)
	{
		CastChecked<UMetaHumanCharacterTestPipeline>(TestHandle->GetStagedPipeline())->EditingSafetyValues = { Value };
		TestHandle->NotifyStagedCollectionModified();
	};
	int32 BusyPreviewChecks = 0;
	const FDelegateHandle BusyPreviewHandle = Collection->OnCollectionBuilt.AddLambda([this, &BusyPreviewChecks, &CollectionPathLiteral]()
	{
		++BusyPreviewChecks;
		RunTestPython(*this, TEXT("Python build_preview raises while the session is applying"), CollectionPathLiteral + TEXT(
			"handle = subsystem.open_collection_session(collection, 'PythonTest')\n"
			"expect_error(lambda: handle.build_preview(), 'busy')\n"));
	});
	EditStagedPipeline(1);
	const bool bBusyApplySucceeded = TestHandle->TryApplyChanges().HasValue();
	Collection->OnCollectionBuilt.Remove(BusyPreviewHandle);
	UTEST_TRUE("Apply with a build-affecting edit succeeds", bBusyApplySucceeded);
	TestEqual(TEXT("The committed build ran the busy build_preview check once"), BusyPreviewChecks, 1);

	// A failed Apply leaves the committed Collection unbuilt, so it declares no parameters, and build_preview reports failure
	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(true);
	ON_SCOPE_EXIT
	{
		UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);
	};
	EditStagedPipeline(2);
	UTEST_TRUE("Apply fails when the build fails", TestHandle->TryApplyChanges().HasError());
	UTEST_FALSE("A failed Apply leaves the committed Collection unbuilt", Collection->IsBuilt());
	RunTestPython(*this, TEXT("Python reports an unbuilt committed Collection and a failed preview build"), CollectionPathLiteral + FString::Printf(TEXT(
		"path = unreal.load_object(None, '%s').get_slot_selections()[0].get_selected_item_path()\n"
		"handle = subsystem.open_collection_session(collection, 'PythonTest')\n"
		"expect_error(lambda: handle.get_committed_instance_parameters(path), \"isn't built\")\n"
		"expect_error(lambda: handle.build_preview(), 'preview build failed')\n"
		"assert handle.is_open() and handle.has_unapplied_edits()\n"), *Instance->GetPathName()));
	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);

	// A Collection owned by another asset, like a MetaHuman Character's, is edited directly and has no session
	UObject* Owner = NewObject<UMetaHumanCharacterTestGeneratedAsset>(Package, TEXT("Owner"), RF_Public | RF_Standalone);
	UMetaHumanCollection* OwnedCollection = NewObject<UMetaHumanCollection>(Owner, TEXT("OwnedCollection"), RF_Transactional);
	OwnedCollection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	TestTrue(TEXT("An owned Collection's pipeline is editable in Details"),
		OwnedCollection->CanEditChange(FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), TEXT("Pipeline"))));
	TestTrue(TEXT("An owned Collection's default Instance is editable in Details"),
		OwnedCollection->GetMutableDefaultInstance()->CanEditChange(FindFProperty<FProperty>(UMetaHumanInstance::StaticClass(), TEXT("SlotSelections"))));
	TestTrue(TEXT("An owned Collection's pipeline object is editable in Details"),
		OwnedCollection->GetMutablePipeline()->CanEditChange(FindFProperty<FProperty>(UMetaHumanCharacterTestPipeline::StaticClass(), TEXT("EditorPipeline"))));
	FPythonCommandEx OwnedCommand;
	OwnedCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	OwnedCommand.Command = FString::Printf(TEXT(
		"import unreal\n"
		"owned = unreal.load_object(None, '%s')\n"
		"key = unreal.load_object(None, '%s').get_slot_selections()[0].get_selected_item_key()\n"
		"owned.get_default_instance().set_single_slot_selection('A', key)\n"
		"assert len(owned.get_default_instance().get_slot_selections()) == 1\n"
		"try:\n"
		"    unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_collection_session(owned, 'PythonTest')\n"
		"    raise AssertionError('a session opened on a Collection that is not an asset')\n"
		"except Exception as error:\n"
		"    assert \"isn't an asset\" in str(error), str(error)\n"
		), *OwnedCollection->GetPathName(), *Instance->GetPathName());
	if (!TestTrue(TEXT("Python edits a non-asset Collection directly and can't open a session on it"), Python->ExecPythonCommandEx(OwnedCommand)))
	{
		AddError(OwnedCommand.CommandResult);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionManualPreviewTest,
	"MetaHuman.Creator.Collection.ManualPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionManualPreviewTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanManualPreview_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->bAutoBuildForPreview = false;
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	Pipeline->bGenerateTestAssembly = true;
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("A"));
	FMetaHumanCharacterPipelineSlot& Slot = Specs.AddSlot(SlotName);
	Slot.bAllowsMultipleSelection = false;
	Slot.BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Slot.AssemblyOutputStruct = FMetaHumanCharacterTestItemAssemblyOutput::StaticStruct();
	Specs.RuntimeSpec->BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Specs.RuntimeSpec->AssemblyOutputStruct = FMetaHumanCharacterTestAssemblyOutput::StaticStruct();
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UDataAsset::StaticClass());
	Pipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	UMetaHumanCharacterTestEditorPipeline* EditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline());
	EditorPipeline->SetPersistentSpecification(Specs.EditorSpec);
	EditorPipeline->bGenerateTestParameters = true;
	FMetaHumanPaletteItemKey KeyA;
	FMetaHumanPaletteItemKey KeyB;
	UTEST_TRUE("Manual preview fixture accepts A", Collection->TryAddItemFromPrincipalAsset(SlotName, NewObject<UMetaHumanCharacterTestGeneratedAsset>(Package, TEXT("PrincipalA")), KeyA));
	UTEST_TRUE("Manual preview fixture accepts B", Collection->TryAddItemFromPrincipalAsset(SlotName, NewObject<UMetaHumanCharacterTestGeneratedAsset>(Package, TEXT("PrincipalB")), KeyB));
	Collection->GetMutableDefaultInstance()->SetSingleSlotSelection(SlotName, KeyA);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> StrongSession(OpenTestCollectionSession(Subsystem, Collection));
	UMetaHumanCollectionSessionHandle* Session = StrongSession.Get();
	UMetaHumanCollection* StagedCollection = Session->GetStagedCollection();
	int32 PreviewBuilds = 0;
	const FDelegateHandle PreviewBuildHandle = StagedCollection->OnCollectionBuilt.AddLambda([&PreviewBuilds]()
	{
		++PreviewBuilds;
	});
	UMetaHumanCharacterPaletteAssetEditor* AssetEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	AssetEditor->SetObjectToEdit(Collection);
	{
		FScopedAssemblyFailureCounter AssemblyFailures;
		AssetEditor->Initialize();
		TestEqual(TEXT("Opening an unbuilt Collection does not attempt assembly"), AssemblyFailures.GetCount(), 0);
	}
	FMetaHumanCharacterPaletteEditorToolkit* Toolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(AssetEditor->GetToolkitForTesting());
	ON_SCOPE_EXIT
	{
		StagedCollection->OnCollectionBuilt.Remove(PreviewBuildHandle);
		Toolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	const FText RebuildPrompt = FText::FromString(TEXT("Click the Rebuild toolbar button to populate viewport"));
	const FText ApplyPrompt = FText::FromString(TEXT("Apply edits to populate viewport"));
	TestFalse(TEXT("Manual-preview fixture starts with an unbuilt Production Collection"), Collection->IsBuilt());
	TestFalse(TEXT("A clean unbuilt Collection does not enable Apply"), IsApplyCommandEnabled(Toolkit));
	TestEqual(TEXT("A clean unbuilt Collection shows the actionable Production rebuild prompt"),
		Toolkit->GetViewportOverlayTextForTesting().ToString(), RebuildPrompt.ToString());

	UMetaHumanInstance* StandaloneInstance = NewObject<UMetaHumanInstance>(Package, TEXT("StandaloneInstance"), RF_Public | RF_Standalone);
	StandaloneInstance->SetMetaHumanCollection(Collection);
	UMetaHumanCharacterPaletteAssetEditor* StandaloneEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	StandaloneEditor->SetObjectToEdit(StandaloneInstance);
	{
		FScopedAssemblyFailureCounter AssemblyFailures;
		StandaloneEditor->Initialize();
		FMetaHumanCharacterPaletteEditorToolkit* StandaloneToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(StandaloneEditor->GetToolkitForTesting());
		const FString StandaloneOverlay = StandaloneToolkit->GetViewportOverlayTextForTesting().ToString();
		TestTrue(TEXT("An unbuilt referenced Collection gives a standalone Instance a meaningful explanation"), !StandaloneOverlay.IsEmpty());
		TestNotEqual(TEXT("A standalone Instance does not show the Collection rebuild-toolbar instruction"), StandaloneOverlay, RebuildPrompt.ToString());
		TestEqual(TEXT("Opening a standalone Instance with an unbuilt referenced Collection does not attempt assembly"), AssemblyFailures.GetCount(), 0);
		StandaloneToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
	}

	UMetaHumanCollection* MissingPipelineCollection = NewObject<UMetaHumanCollection>(Package, TEXT("MissingPipelineCollection"), RF_Public | RF_Standalone);
	UMetaHumanCharacterPaletteAssetEditor* MissingPipelineEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	MissingPipelineEditor->SetObjectToEdit(MissingPipelineCollection);
	{
		FScopedAssemblyFailureCounter AssemblyFailures;
		MissingPipelineEditor->Initialize();
		FMetaHumanCharacterPaletteEditorToolkit* MissingPipelineToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(MissingPipelineEditor->GetToolkitForTesting());
		TestEqual(TEXT("A Collection without a Pipeline receives the same actionable rebuild instruction"),
			MissingPipelineToolkit->GetViewportOverlayTextForTesting().ToString(), RebuildPrompt.ToString());
		TestEqual(TEXT("A missing Pipeline does not produce a generic assembly-failure report"), AssemblyFailures.GetCount(), 0);
		MissingPipelineToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
	}

	const TSharedRef<FUICommandInfo> RebuildCommand = FMetaHumanCharacterPaletteEditorCommands::Get().RebuildProduction.ToSharedRef();
	TestTrue(TEXT("The real Production rebuild toolbar command is available"), Toolkit->GetToolkitCommands()->CanExecuteAction(RebuildCommand));
	{
		FScopedAssemblyFailureCounter AssemblyFailures;
		TestTrue(TEXT("The real toolbar rebuild populates Production"), Toolkit->GetToolkitCommands()->ExecuteAction(RebuildCommand));
		Toolkit->RefreshSharedCollectionPresentationForTesting();
		TestEqual(TEXT("An unbuilt Collection is not assembled before its Production build"), AssemblyFailures.GetCount(), 0);
	}
	TestTrue(TEXT("The Production toolbar command builds the Collection"), Collection->IsBuilt());
	TestTrue(TEXT("The real Production rebuild displays an assembled preview actor"),
		IsValid(Toolkit->GetPreviewActorForTesting()) && Session->GetStagedInstance()->IsAssembled());
	TestTrue(TEXT("A successful Production assembly clears the overlay"), Toolkit->GetViewportOverlayTextForTesting().IsEmpty());

	// Let the real Apply command own the transaction that records the validation fix.
	UMetaHumanCharacterTestEditorPipeline* ValidationEditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Session->GetStagedPipeline()->GetMutableEditorPipeline());
	ValidationEditorPipeline->bEditDuringValidation = true;
	const int32 ValidationValueBeforeBuild = ValidationEditorPipeline->EditingSafetyValue;
	Session->NotifyStagedCollectionModified();
	TestTrue(TEXT("The real Apply toolbar command builds through validation"), Toolkit->GetToolkitCommands()->ExecuteAction(FMetaHumanCharacterPaletteEditorCommands::Get().Apply.ToSharedRef()));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestEqual(TEXT("Production validation performed its real authoring fix"),
		CastChecked<UMetaHumanCharacterTestEditorPipeline>(Collection->GetMutablePipeline()->GetMutableEditorPipeline())->EditingSafetyValue, ValidationValueBeforeBuild + 1);
	TestTrue(TEXT("Successful validation build leaves the overlay clear"), Toolkit->GetViewportOverlayTextForTesting().IsEmpty());
	TestTrue(TEXT("Undo reverses the actual validation fix"), GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestFalse(TEXT("Undo leaves the source Collection explicitly unbuilt"), Collection->IsBuilt());
	TestTrue(TEXT("Undo restores the edits pending before Apply"), IsApplyCommandEnabled(Toolkit));
	TestEqual(TEXT("Undo of Apply shows the pending-edit instruction"),
		Toolkit->GetViewportOverlayTextForTesting().ToString(), ApplyPrompt.ToString());
	TestTrue(TEXT("Redo reapplies the actual validation fix"), GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestFalse(TEXT("Redo leaves stale Production output unbuilt"), Collection->IsBuilt());
	TestFalse(TEXT("Redo of source validation does not enable Apply"), IsApplyCommandEnabled(Toolkit));
	TestEqual(TEXT("Clean redo of validation retains the Production rebuild prompt"),
		Toolkit->GetViewportOverlayTextForTesting().ToString(), RebuildPrompt.ToString());
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Collection->GetMutablePipeline()->GetMutableEditorPipeline())->bEditDuringValidation = false;
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Session->GetStagedPipeline()->GetMutableEditorPipeline())->bEditDuringValidation = false;
	TestTrue(TEXT("The real Production rebuild toolbar command recovers after Undo/Redo"), Toolkit->GetToolkitCommands()->ExecuteAction(RebuildCommand));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("The recovered Production Collection is built"), Collection->IsBuilt());
	TestTrue(TEXT("The recovered Production assembly clears the stale message"), Toolkit->GetViewportOverlayTextForTesting().IsEmpty());
	TestTrue(TEXT("The recovered Production assembly displays an actor"), IsValid(Toolkit->GetPreviewActorForTesting()) && Session->GetStagedInstance()->IsAssembled());
	UTEST_FALSE("Apply leaves staging unbuilt, as in the real editor", Session->GetStagedCollection()->IsBuilt());
	// Every Build replaces or clears built data, so an unchanged build ID proves Production was not rebuilt later.
	const FGuid ProductionBuildId = UMetaHumanCharacterTestEditorPipeline::GetBuildId(Collection);
	UTEST_TRUE("Production baseline records its build ID", ProductionBuildId.IsValid());
	const auto VerifyProductionPreview = [this, Toolkit, Collection, Session, ProductionBuildId, &PreviewBuilds](const TCHAR* Context)
	{
		AMetaHumanCharacterTestActor* Actor = Cast<AMetaHumanCharacterTestActor>(Toolkit->GetPreviewActorForTesting());
		TestTrue(Context, IsValid(Actor) && Actor->GetRetainedMetaHumanInstance() == Session->GetStagedInstance() && Session->GetStagedInstance()->IsAssembled());
		TestTrue(TEXT("Assembly continues to use committed Production data"), Session->GetStagedInstance()->GetMetaHumanCollection() == Collection);
		TestTrue(TEXT("Manual preview edits do not build Production"), UMetaHumanCharacterTestEditorPipeline::GetBuildId(Collection) == ProductionBuildId);
		TestEqual(TEXT("Manual preview edits do not build staging"), PreviewBuilds, 0);
		TestFalse(TEXT("Staging remains unbuilt with Auto-Build Preview off"), Session->GetStagedCollection()->IsBuilt());
	};
	VerifyProductionPreview(TEXT("Clean manual-preview workspace spawns a real preview actor"));
	UTEST_TRUE("Real UI selects A's Details", Toolkit->GetItemsViewForTesting()->SelectItemForTesting(KeyA));
	AActor* ActorBeforeCosmetic = Toolkit->GetPreviewActorForTesting();
	// Every assembly request clears or replaces the Instance's output, so an unchanged assembly ID proves no reassembly.
	const FGuid AssemblyBeforeCosmetic = UMetaHumanCharacterTestPipeline::GetAssemblyId(Session->GetStagedInstance());
	UTEST_TRUE("The preview Instance records its assembly ID", AssemblyBeforeCosmetic.IsValid());
	UTEST_TRUE("Real Details handle authors the cosmetic name", EditSelectedItemDisplayName(Toolkit, FText::FromString(TEXT("Manual preview A"))));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Cosmetic edits remain pending without build-affecting dirtiness"), Session->HasCollectionEdits() && !Session->GetSession()->HasCollectionBuildEdits() && IsApplyCommandEnabled(Toolkit));
	TestTrue(TEXT("Cosmetic presentation leaves the displayed actor intact"), Toolkit->GetPreviewActorForTesting() == ActorBeforeCosmetic);
	TestTrue(TEXT("Cosmetic presentation does not reassemble"), UMetaHumanCharacterTestPipeline::GetAssemblyId(Session->GetStagedInstance()) == AssemblyBeforeCosmetic);
	UTEST_TRUE("Cosmetic Undo uses the Details-owned transaction", GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	VerifyProductionPreview(TEXT("Cosmetic Undo preserves the Production preview"));
	UTEST_TRUE("Cosmetic Redo uses the Details-owned transaction", GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	VerifyProductionPreview(TEXT("Cosmetic Redo preserves the Production preview"));
	TestFalse(TEXT("Cosmetic Undo/Redo does not manufacture build-affecting dirtiness"), Session->GetSession()->HasCollectionBuildEdits());
	TestTrue(TEXT("Cosmetic Undo/Redo leaves the same actor displayed"), Toolkit->GetPreviewActorForTesting() == ActorBeforeCosmetic);
	UTEST_TRUE("Real UI activates B after the pending cosmetic edit", Toolkit->ActivateItemForTesting(KeyB));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	VerifyProductionPreview(TEXT("B still has a live assembled preview with Auto-Build Preview off"));
	TestTrue(TEXT("B is the selected default item"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1 && Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == KeyB);
	UTEST_TRUE("Real UI selects B's Details", Toolkit->GetItemsViewForTesting()->SelectItemForTesting(KeyB));
	AActor* ActorWithPendingSelection = Toolkit->GetPreviewActorForTesting();
	const FGuid AssemblyWithPendingSelection = UMetaHumanCharacterTestPipeline::GetAssemblyId(Session->GetStagedInstance());
	UTEST_TRUE("The pending-selection preview records its assembly ID", AssemblyWithPendingSelection.IsValid());
	UTEST_TRUE("Real Details edits B's name while Instance edits are pending", EditSelectedItemDisplayName(Toolkit, FText::FromString(TEXT("Manual preview B"))));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Cosmetic edit with Instance dirtiness preserves the live actor"), Toolkit->GetPreviewActorForTesting() == ActorWithPendingSelection);
	TestTrue(TEXT("Cosmetic edit with Instance dirtiness does not reassemble"), UMetaHumanCharacterTestPipeline::GetAssemblyId(Session->GetStagedInstance()) == AssemblyWithPendingSelection);
	VerifyProductionPreview(TEXT("Pending cosmetic and selection edits remain usable without builds"));
	UTEST_TRUE("Real UI activates A again without an Apply or build", Toolkit->ActivateItemForTesting(KeyA));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	VerifyProductionPreview(TEXT("Returning to A keeps a live assembled preview"));
	UTEST_TRUE("Selection Undo uses the real UI-owned transaction", GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	VerifyProductionPreview(TEXT("Selection Undo retains the assembled Production preview"));
	TestTrue(TEXT("Selection Undo returns to B"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1 && Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == KeyB);
	UTEST_TRUE("Selection Redo uses the real UI-owned transaction", GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	VerifyProductionPreview(TEXT("Selection Redo retains the assembled Production preview"));

	// A preview update can run while an outer transaction is open (the color picker keeps one open while it's
	// shown). Undoing that transaction must not resurrect the preview actor the update replaced.
	AActor* ActorBeforeOuterTransaction = Toolkit->GetPreviewActorForTesting();
	const auto CountLivePreviewActors = [ActorBeforeOuterTransaction]()
	{
		int32 Count = 0;
		for (TActorIterator<AActor> It(ActorBeforeOuterTransaction->GetWorld(), ActorBeforeOuterTransaction->GetClass()); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				++Count;
			}
		}
		return Count;
	};
	TestEqual(TEXT("One live preview actor before the outer transaction"), CountLivePreviewActors(), 1);
	GEditor->BeginTransaction(FText::FromString(TEXT("Outer transaction, as the color picker opens")));
	const bool bActivatedInsideOuterTransaction = Toolkit->ActivateItemForTesting(KeyB);
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	GEditor->EndTransaction();
	UTEST_TRUE("Real UI activates B inside an outer transaction", bActivatedInsideOuterTransaction);
	TestTrue(TEXT("The preview update inside the outer transaction replaced the actor"), Toolkit->GetPreviewActorForTesting() != ActorBeforeOuterTransaction);
	UTEST_TRUE("The outer transaction supports Undo", GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestEqual(TEXT("Undo leaves exactly one live preview actor"), CountLivePreviewActors(), 1);
	TestFalse(TEXT("Undo doesn't resurrect the replaced preview actor"), IsValid(ActorBeforeOuterTransaction) && !ActorBeforeOuterTransaction->IsActorBeingDestroyed());
	VerifyProductionPreview(TEXT("The tracked preview actor survives the outer transaction's Undo"));
	TestTrue(TEXT("Outer transaction Undo returns to A"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1 && Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == KeyA);
	UTEST_TRUE("Real UI selects A for the build-affecting control", Toolkit->GetItemsViewForTesting()->SelectItemForTesting(KeyA));
	UTEST_TRUE("Real Details handle accepts a genuinely build-affecting Variation", EditSelectedItemVariation(Toolkit, TEXT("NeedsPreviewBuild")));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestEqual(TEXT("Dirty edits without a Preview build show the Apply instruction"),
		Toolkit->GetViewportOverlayTextForTesting().ToString(), ApplyPrompt.ToString());
	TestTrue(TEXT("Variation requests an explicit preview build rather than using mismatched Production data"), Session->GetSession()->HasCollectionBuildEdits() && Toolkit->DoesPreviewNeedBuildForTesting());
	TestTrue(TEXT("Build-affecting edits switch assembly to staging"), Session->GetStagedInstance()->GetMetaHumanCollection() == Session->GetStagedCollection());
	TestTrue(TEXT("Auto-Build Preview off never implicitly builds staging"), PreviewBuilds == 0 && !StagedCollection->IsBuilt());
	TestTrue(TEXT("Build-affecting staging edits never implicitly build Production"), UMetaHumanCharacterTestEditorPipeline::GetBuildId(Collection) == ProductionBuildId);
	UTEST_TRUE("Cosmetic edits remain accepted after a build-affecting edit", EditSelectedItemDisplayName(Toolkit, FText::FromString(TEXT("Still needs a preview build"))));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Cosmetic edits cannot clear pending build-affecting dirtiness"), Session->GetSession()->HasCollectionBuildEdits());
	UTEST_TRUE("User explicitly enables Auto-Build Preview", Toolkit->GetToolkitCommands()->ExecuteAction(FMetaHumanCharacterPaletteEditorCommands::Get().AutoBuildPreview.ToSharedRef()));
	FMetaHumanPaletteItemKey RenamedKey = KeyA;
	RenamedKey.Variation = TEXT("NeedsPreviewBuild");
	UTEST_TRUE("Real UI activation now builds the requested preview", Toolkit->ActivateItemForTesting(RenamedKey));
	TestTrue(TEXT("The preview build's own invalidation doesn't discard the editor's assembly"),
		Session->GetStagedInstance()->IsAssembled() && IsValid(Toolkit->GetPreviewActorForTesting()));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("The requested Preview build restores a valid assembled actor"), Session->GetStagedCollection()->IsBuilt() && Session->GetStagedInstance()->IsAssembled() && IsValid(Toolkit->GetPreviewActorForTesting()));
	TestEqual(TEXT("Explicitly enabling preview work produces exactly one Preview build"), PreviewBuilds, 1);
	UTEST_TRUE("User turns Auto-Build Preview back off", Toolkit->GetToolkitCommands()->ExecuteAction(FMetaHumanCharacterPaletteEditorCommands::Get().AutoBuildPreview.ToSharedRef()));
	UTEST_TRUE("Actual toolbar Apply commits the mixed edits", Toolkit->GetToolkitCommands()->ExecuteAction(FMetaHumanCharacterPaletteEditorCommands::Get().Apply.ToSharedRef()));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Successful Apply and displayed actor clear the overlay"), Toolkit->GetViewportOverlayTextForTesting().IsEmpty());
	TestFalse(TEXT("Successful Apply clears the pending build classification"), Session->GetSession()->HasCollectionBuildEdits());
	TestFalse(TEXT("Successful Apply once again leaves staging unbuilt"), Session->GetStagedCollection()->IsBuilt());
	TestTrue(TEXT("Apply restores the live Production preview with Auto-Build off"), !Collection->bAutoBuildForPreview && Session->GetStagedInstance()->GetMetaHumanCollection() == Collection && IsValid(Toolkit->GetPreviewActorForTesting()));

	// Exercise a genuine failed assembly through real selection/UI routing, then recover through the same route.
	UMetaHumanCharacterTestPipeline* CommittedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	CommittedPipeline->bGenerateTestAssembly = false;
	// Tile activation assembles immediately, and the pending shared-session refresh retries it.
	AddExpectedError(TEXT("Failed to assemble MetaHuman Instance"), EAutomationExpectedErrorFlags::Contains, 2, false);
	TestTrue(TEXT("Real tile activation reaches the mock pipeline's failed assembly"), Toolkit->ActivateItemForTesting(KeyB));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	const FString AssemblyFailureOverlay = Toolkit->GetViewportOverlayTextForTesting().ToString();
	TestTrue(TEXT("A genuine assembly failure leaves a persistent meaningful overlay"),
		!AssemblyFailureOverlay.IsEmpty() && AssemblyFailureOverlay != RebuildPrompt.ToString() && AssemblyFailureOverlay != ApplyPrompt.ToString()
		&& (AssemblyFailureOverlay.Contains(TEXT("fail"), ESearchCase::IgnoreCase) || AssemblyFailureOverlay.Contains(TEXT("assembl"), ESearchCase::IgnoreCase)));
	CommittedPipeline->bGenerateTestAssembly = true;
	TestTrue(TEXT("Real tile activation successfully reassembles after failure"), Toolkit->ActivateItemForTesting(RenamedKey));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Successful displayed assembly clears the prior failure message"), Toolkit->GetViewportOverlayTextForTesting().IsEmpty());
	TestTrue(TEXT("Successful recovery displays the actual preview actor"), IsValid(Toolkit->GetPreviewActorForTesting()) && Session->GetStagedInstance()->IsAssembled());
	TestFalse(TEXT("Auto-Build Preview remains off after manual recovery"), Collection->bAutoBuildForPreview);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanHandleDeclaredParameterOverrideTypeTest,
	"MetaHuman.Creator.Collection.HandleDeclaredParameterOverrideType",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanHandleDeclaredParameterOverrideTypeTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanParameterType_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(
		UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	UMetaHumanCharacterTestEditorPipeline* EditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline());
	Pipeline->bGenerateTestAssembly = true;
	EditorPipeline->bGenerateTestParameters = true;

	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("ParameterTypeSlot"));
	FMetaHumanCharacterPipelineSlot& Slot = Specs.AddSlot(SlotName);
	Slot.BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Slot.AssemblyOutputStruct = FMetaHumanCharacterTestItemAssemblyOutput::StaticStruct();
	Slot.AssemblyOutputMapping.Method = EMetaHumanAssemblyOutputMappingMethod::ArrayProperty;
	Slot.AssemblyOutputMapping.PipelineOutputPropertyName = GET_MEMBER_NAME_CHECKED(FMetaHumanCharacterTestAssemblyOutput, Items);
	Specs.RuntimeSpec->BuildOutputStruct = FMetaHumanCharacterTestBuildOutput::StaticStruct();
	Specs.RuntimeSpec->AssemblyOutputStruct = FMetaHumanCharacterTestAssemblyOutput::StaticStruct();
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(USkeletalMesh::StaticClass());
	Pipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	EditorPipeline->SetPersistentSpecification(Specs.EditorSpec);

	UMetaHumanWardrobeItem* WardrobeItem = NewObject<UMetaHumanWardrobeItem>(Collection);
	WardrobeItem->PrincipalAsset = FSoftObjectPath(NewObject<USkeletalMesh>(Package, TEXT("Principal")));
	WardrobeItem->SetPipeline(NewObject<UMetaHumanCharacterTestItemPipeline>(WardrobeItem));
	FMetaHumanCharacterPaletteItem Item;
	Item.WardrobeItem = WardrobeItem;
	Item.SlotName = SlotName;
	UTEST_TRUE("The fixture accepts an item", Collection->TryAddItem(Item));

	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Status)
	{
		BuildStatus = Status;
	}));
	UTEST_TRUE("The fixture builds declared parameter defaults", BuildStatus == EMetaHumanBuildStatus::Succeeded);
	const FMetaHumanPaletteItemPath ItemPath(Item.GetItemKey());

	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanInstance* Instance = nullptr;
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
		if (Instance)
		{
			Subsystem->ReleaseInstanceSession(Instance, true);
		}
	};
	UMetaHumanCollectionSessionHandle* CollectionHandle = OpenTestCollectionSession(Subsystem, Collection);
	TestNotNull(TEXT("The Collection handle opens"), CollectionHandle);
	if (!CollectionHandle)
	{
		return false;
	}
	UMetaHumanCollection* StagedCollection = CollectionHandle->GetStagedCollection();
	int32 StagedBuildCount = 0;
	int32 CommittedBuildCount = 0;
	const FDelegateHandle StagedBuildHandle = StagedCollection->OnCollectionBuilt.AddLambda([&StagedBuildCount]()
	{
		++StagedBuildCount;
	});
	const FDelegateHandle CommittedBuildHandle = Collection->OnCollectionBuilt.AddLambda([&CommittedBuildCount]()
	{
		++CommittedBuildCount;
	});
	ON_SCOPE_EXIT
	{
		StagedCollection->OnCollectionBuilt.Remove(StagedBuildHandle);
		Collection->OnCollectionBuilt.Remove(CommittedBuildHandle);
	};
	TestTrue(TEXT("Collection preview builds staged parameter declarations"), CollectionHandle->BuildPreview());
	TestTrue(TEXT("The staged Collection is built before reading its declarations"), StagedCollection->IsBuilt());
	const int32 BuildCountAfterPreview = StagedBuildCount;
	UMetaHumanInstance* StagedCollectionInstance = CollectionHandle->GetStagedInstance();
	TestFalse(TEXT("The staged default Instance starts unassembled"), StagedCollectionInstance->IsAssembled());
	const auto FindScale = [this](const TArray<FMetaHumanCharacterInstanceParameter>& Parameters, const TCHAR* Label) -> const FMetaHumanCharacterInstanceParameter*
	{
		const FMetaHumanCharacterInstanceParameter* Parameter = Parameters.FindByPredicate([](const FMetaHumanCharacterInstanceParameter& Candidate)
		{
			return Candidate.Name == TEXT("Scale");
		});
		TestNotNull(Label, Parameter);
		return Parameter;
	};
	const auto VerifyFloat = [this](const FMetaHumanCharacterInstanceParameter* Parameter, const TCHAR* Label, float ExpectedValue)
	{
		if (!Parameter)
		{
			return;
		}
		float Value = 0.0f;
		TestTrue(FString::Printf(TEXT("%s reads as a float"), Label), UMetaHumanCharacterInstanceParameterBlueprintLibrary::GetFloatInstanceParameter(*Parameter, Value));
		TestEqual(Label, Value, ExpectedValue);
	};

	FInstancedPropertyBag StringOverride;
	StringOverride.AddProperty(TEXT("Scale"), EPropertyBagPropertyType::String);
	UTEST_TRUE("The raw string override is initialized", StringOverride.SetValueString(TEXT("Scale"), TEXT("not a float")) == EPropertyBagResult::Success);
	UTEST_TRUE("The Collection handle stores the raw override", CollectionHandle->SetInstanceParameterOverrides(ItemPath, StringOverride));
	VerifyFloat(FindScale(CollectionHandle->GetInstanceParameters(ItemPath), TEXT("The Collection handle binds the declared Scale")),
		TEXT("Declared Collection Scale ignores a mismatched raw override"), 0.25f);
	const FInstancedPropertyBag CollectionRawOverride = StagedCollectionInstance->GetInstanceParameterOverrides(ItemPath);
	TestTrue(TEXT("Reading the Collection parameter preserves the raw string override"), CollectionRawOverride.GetValueString(TEXT("Scale")).HasValue()
		&& CollectionRawOverride.GetValueString(TEXT("Scale")).GetValue() == TEXT("not a float"));
	TestFalse(TEXT("Reading the Collection default does not assemble"), StagedCollectionInstance->IsAssembled());

	FInstancedPropertyBag FloatOverride;
	FloatOverride.AddProperty(TEXT("Scale"), EPropertyBagPropertyType::Float);
	UTEST_TRUE("The matching float override is initialized", FloatOverride.SetValueFloat(TEXT("Scale"), 0.75f) == EPropertyBagResult::Success);
	UTEST_TRUE("The Collection handle stores the matching float override", CollectionHandle->SetInstanceParameterOverrides(ItemPath, FloatOverride));
	VerifyFloat(FindScale(CollectionHandle->GetInstanceParameters(ItemPath), TEXT("The Collection handle rebinds declared Scale")),
		TEXT("A matching Collection float override takes precedence"), 0.75f);

	Instance = NewObject<UMetaHumanInstance>(Package, TEXT("StandaloneInstance"), RF_Public | RF_Standalone | RF_Transactional);
	Instance->SetMetaHumanCollection(Collection);
	UMetaHumanInstanceSessionHandle* InstanceHandle = OpenTestInstanceSession(Subsystem, Instance);
	TestNotNull(TEXT("The standalone Instance handle opens"), InstanceHandle);
	if (!InstanceHandle)
	{
		return false;
	}
	UMetaHumanInstance* StagedStandaloneInstance = InstanceHandle->GetStagedInstance();
	TestFalse(TEXT("The staged standalone Instance starts unassembled"), StagedStandaloneInstance->IsAssembled());
	UTEST_TRUE("The standalone Instance handle stores the mismatched raw override", InstanceHandle->SetInstanceParameterOverrides(ItemPath, StringOverride));
	VerifyFloat(FindScale(InstanceHandle->GetInstanceParameters(ItemPath), TEXT("The standalone Instance handle binds declared Scale")),
		TEXT("Declared standalone Instance Scale ignores a mismatched raw override"), 0.25f);
	const FInstancedPropertyBag InstanceRawOverride = StagedStandaloneInstance->GetInstanceParameterOverrides(ItemPath);
	TestTrue(TEXT("Reading the standalone Instance parameter preserves the raw string override"), InstanceRawOverride.GetValueString(TEXT("Scale")).HasValue()
		&& InstanceRawOverride.GetValueString(TEXT("Scale")).GetValue() == TEXT("not a float"));
	TestFalse(TEXT("Reading the standalone Instance default does not assemble"), StagedStandaloneInstance->IsAssembled());
	UTEST_TRUE("The standalone Instance handle stores a matching float override", InstanceHandle->SetInstanceParameterOverrides(ItemPath, FloatOverride));
	VerifyFloat(FindScale(InstanceHandle->GetInstanceParameters(ItemPath), TEXT("The standalone Instance handle rebinds declared Scale")),
		TEXT("A matching standalone Instance float override takes precedence"), 0.75f);
	TestEqual(TEXT("Bound getters do not trigger another staged Collection build"), StagedBuildCount, BuildCountAfterPreview);
	TestEqual(TEXT("Bound getters do not build the committed Collection"), CommittedBuildCount, 0);
	TestFalse(TEXT("Reading matching overrides leaves the staged default Instance unassembled"), StagedCollectionInstance->IsAssembled());
	TestFalse(TEXT("Reading matching overrides leaves the staged standalone Instance unassembled"), StagedStandaloneInstance->IsAssembled());

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionDefaultInstanceApplyTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.DefaultInstanceApply",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionDefaultInstanceApplyTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanDefaultInstanceApply_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone);
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("A"));
	Specs.AddSlot(SlotName).bAllowsMultipleSelection = false;
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UDataAsset::StaticClass());
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	Pipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	UMetaHumanCharacterTestEditorPipeline* EditorPipeline = CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline());
	EditorPipeline->SetPersistentSpecification(Specs.EditorSpec);
	EditorPipeline->bGenerateTestAsset = true;
	UDataAsset* Principal = NewObject<UMetaHumanCharacterTestGeneratedAsset>(Package, TEXT("Principal"));
	FMetaHumanPaletteItemKey ItemKey;
	UTEST_TRUE("Default-Instance fixture accepts its principal asset", Collection->TryAddItemFromPrincipalAsset(SlotName, Principal, ItemKey));
	Collection->SetQuality(EMetaHumanCharacterPaletteBuildQuality::Production);
	EMetaHumanBuildStatus BuildStatus = EMetaHumanBuildStatus::Failed;
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Status)
	{
		BuildStatus = Status;
	}));
	UTEST_TRUE("Default-Instance fixture has Production output", BuildStatus == EMetaHumanBuildStatus::Succeeded);
	const uint8* BuiltOutputMemory = Collection->GetBuiltData().PaletteBuiltData.ItemBuiltData.View().Find(FMetaHumanPaletteItemPath())->BuildOutput.GetMemory();
	UMetaHumanCharacterTestGeneratedAsset* GeneratedAsset = UMetaHumanCharacterTestEditorPipeline::GetGeneratedTestAsset(Collection);
	const FGuid BuildId = UMetaHumanCharacterTestEditorPipeline::GetBuildId(Collection);
	int32 SourceBuildNotifications = 0;
	const FDelegateHandle BuildHandle = Collection->OnCollectionBuilt.AddLambda([&SourceBuildNotifications]()
	{
		++SourceBuildNotifications;
	});
	UMetaHumanCharacterPaletteAssetEditor* AssetEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	AssetEditor->SetObjectToEdit(Collection);
	AddExpectedError(TEXT("Failed to assemble MetaHuman Instance"), EAutomationExpectedErrorFlags::Contains, 5, false);
	AssetEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* Toolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(AssetEditor->GetToolkitForTesting());
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* Session = OpenTestCollectionSession(Subsystem, Collection);
	ON_SCOPE_EXIT
	{
		Collection->OnCollectionBuilt.Remove(BuildHandle);
		Toolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	// Build the shared staging for real, so that any later preview build request is observable.
	EMetaHumanBuildStatus PreviewBuildStatus = EMetaHumanBuildStatus::Failed;
	Session->GetStagedCollection()->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda(
		[&PreviewBuildStatus](EMetaHumanBuildStatus Status)
		{
			PreviewBuildStatus = Status;
		}));
	UTEST_TRUE("Building the shared staging satisfies the editor's preview build request",
		PreviewBuildStatus == EMetaHumanBuildStatus::Succeeded && !Toolkit->DoesPreviewNeedBuildForTesting());
	Session->GetStagedInstance()->SetSingleSlotSelection(SlotName, ItemKey);
	Session->NotifyStagedInstanceModified();
	TestTrue(TEXT("A selection edit dirties only the default Instance"), Session->HasInstanceEdits() && !Session->HasCollectionEdits());
	const TSharedRef<FUICommandInfo> ApplyCommand = FMetaHumanCharacterPaletteEditorCommands::Get().Apply.ToSharedRef();
	TestTrue(TEXT("Actual toolbar Apply commits a default-Instance-only selection"), Toolkit->GetToolkitCommands()->ExecuteAction(ApplyCommand));
	TestTrue(TEXT("Applied default selection retains the selected key"), Collection->K2_GetDefaultInstance()->GetSlotSelections().Num() == 1
		&& Collection->K2_GetDefaultInstance()->GetSlotSelections()[0].SelectedItem == ItemKey);
	TestFalse(TEXT("Default-Instance Apply clears pending edits"), Session->HasUnappliedEdits());
	TestFalse(TEXT("Default-Instance Apply does not request a new preview Collection build"), Toolkit->DoesPreviewNeedBuildForTesting());

	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	if (!TestTrue(TEXT("Default-Instance Apply regression requires actual Python"), Python && Python->IsPythonAvailable()))
	{
		return false;
	}
	FPythonCommandEx PythonCommand;
	PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	PythonCommand.Command = FString::Printf(TEXT(
		"import unreal\n"
		"collection = unreal.load_object(None, '%s')\n"
		"session = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_collection_session(collection, 'PythonTest')\n"
		"assert session.remove_slot_selection(session.get_staged_instance().get_slot_selections()[0])\n"
		"assert session.apply_changes()\n"
		"assert not session.is_open(), 'Apply closes script handles'\n"
		"assert collection.get_default_instance().get_slot_selections() == []\n"), *Collection->GetPathName());
	if (!TestTrue(TEXT("Actual Python default-only Apply commits removal without a Collection build"), Python->ExecPythonCommandEx(PythonCommand)))
	{
		AddError(PythonCommand.CommandResult);
		return false;
	}
	TestTrue(TEXT("Default-only Apply preserves the committed Pipeline identity"), Collection->GetMutablePipeline() == Pipeline);
	TestTrue(TEXT("Default-only Apply issues no Production build requests"), BuildId.IsValid() && UMetaHumanCharacterTestEditorPipeline::GetBuildId(Collection) == BuildId);
	TestEqual(TEXT("Default-only Apply emits no Collection-built notification"), SourceBuildNotifications, 0);
	TestTrue(TEXT("Default-only Apply retains the original built-output storage"), Collection->GetBuiltData().PaletteBuiltData.ItemBuiltData.View().Find(FMetaHumanPaletteItemPath())->BuildOutput.GetMemory() == BuiltOutputMemory);
	TestTrue(TEXT("Default-only Apply retains generated asset identity and ownership"), UMetaHumanCharacterTestEditorPipeline::GetGeneratedTestAsset(Collection) == GeneratedAsset
		&& GeneratedAsset && GeneratedAsset->GetOuter() == Collection && !GeneratedAsset->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Default-only Apply preserves Production quality and validity"), Collection->IsBuilt() && Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production);
	TestTrue(TEXT("Default-only Apply dirties the package for persistence"), Package->IsDirty());

	Session->NotifyStagedInstanceModified();
	TestTrue(TEXT("Supplied build input still forces an explicit Production build"), Session->ApplyChangesWithBuildInput(FInstancedStruct::Make<FMetaHumanStructTransportTestBuildInput>()));
	TestEqual(TEXT("Explicit input emits a Production-built notification"), SourceBuildNotifications, 1);
	Session->NotifyStagedInstanceModified();
	Session->NotifyStagedCollectionModified();
	TestTrue(TEXT("Mixed Collection/default edits still build Production output"), Session->ApplyChanges());
	TestEqual(TEXT("Mixed Apply emits another Production-built notification"), SourceBuildNotifications, 2);

	// Use the real property handle's transaction; do not supply a test transaction or transactional flags.
	Collection->bAutoBuildForPreview = false;
	Session->GetStagedCollection()->bAutoBuildForPreview = false;
	// Apply replaces authoring graphs; consume its queued presentation refresh before editing a tile.
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Details transaction fixture selects its item"), Toolkit->GetItemsViewForTesting()->SelectItemForTesting(ItemKey));
	Toolkit->GetItemsViewForTesting()->SetSlotFilterForTesting(SlotName);
	UTEST_TRUE("Real UI selects the default item before its Variation rename", Toolkit->ActivateItemForTesting(ItemKey));
	FInstancedPropertyBag RenameParameters;
	RenameParameters.AddProperty(TEXT("Count"), EPropertyBagPropertyType::Int32);
	UTEST_TRUE("Rename parameter fixture accepts its value", RenameParameters.SetValueInt32(TEXT("Count"), 19) == EPropertyBagResult::Success);
	Toolkit->EditInstanceParametersForTesting(FMetaHumanPaletteItemPath(ItemKey), RenameParameters);
	int32 DetailsKeyRemaps = 0;
	const FDelegateHandle RemapHandle = Session->GetSession()->OnItemKeyChanged.AddLambda([&DetailsKeyRemaps](const FMetaHumanPaletteItemKey&, const FMetaHumanPaletteItemKey&)
	{
		++DetailsKeyRemaps;
	});
	ON_SCOPE_EXIT
	{
		Session->GetSession()->OnItemKeyChanged.Remove(RemapHandle);
	};
	const FName DetailsVariation(TEXT("DetailsTransactionVariation"));
	UTEST_TRUE("Actual Details property-handle Variation edit succeeds", EditSelectedItemVariation(Toolkit, DetailsVariation));
	FMetaHumanCharacterPaletteItem RenamedItem;
	UTEST_TRUE("Details writes the new Variation into shared staging", Session->GetStagedCollection()->TryFindItem(Toolkit->GetSelectedItemKeyForTesting(), RenamedItem));
	const FMetaHumanPaletteItemKey RenamedKey = RenamedItem.GetItemKey();
	TestEqual(TEXT("Details authored the expected Variation"), RenamedItem.Variation, DetailsVariation);
	TestEqual(TEXT("Details forward edit emits its key mapping"), DetailsKeyRemaps, 1);
	TestTrue(TEXT("Variation edit keeps the default selection on the renamed item"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1
		&& Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == RenamedKey);
	const auto RenamedParameter = Session->GetStagedInstance()->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(RenamedKey)).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Variation edit carries the selected item's parameter overrides"), RenamedParameter.IsValid() && RenamedParameter.GetValue() == 19);
	TestFalse(TEXT("Variation edit leaves no overrides at the old key"), Session->GetStagedInstance()->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ItemKey)).IsValid());
	UTEST_TRUE("One Undo targets the real Details edit", GEditor->UndoTransaction());
	TestEqual(TEXT("Details Undo emits the reverse key mapping"), DetailsKeyRemaps, 2);
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Details Undo restores the original staged key"), Session->GetStagedCollection()->ContainsItem(ItemKey) && !Session->GetStagedCollection()->ContainsItem(RenamedKey));
	TestTrue(TEXT("Details Undo restores tile selection"), Toolkit->GetSelectedItemKeyForTesting() == ItemKey);
	TestEqual(TEXT("Details Undo restores the wrapper Variation"), GetSelectedItemVariation(Toolkit), ItemKey.Variation);
	TestTrue(TEXT("Details Undo retains the active filter"), Toolkit->GetItemsViewForTesting()->HasSlotFilterForTesting(SlotName));
	TestTrue(TEXT("One Variation Undo restores the old default selection"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1
		&& Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == ItemKey);
	const auto UndoneRenameParameter = Session->GetStagedInstance()->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath(ItemKey)).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Variation Undo restores the old parameter path and value"), UndoneRenameParameter.IsValid() && UndoneRenameParameter.GetValue() == 19);
	UTEST_TRUE("Details edit supports one Redo", GEditor->RedoTransaction());
	TestEqual(TEXT("Details Redo emits its key mapping"), DetailsKeyRemaps, 3);
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Details Redo restores the renamed staged key and tile"), Session->GetStagedCollection()->ContainsItem(RenamedKey) && Toolkit->GetSelectedItemKeyForTesting() == RenamedKey);
	TestEqual(TEXT("Details Redo restores the displayed Variation"), GetSelectedItemVariation(Toolkit), DetailsVariation);
	TestTrue(TEXT("One Variation Redo restores the renamed default selection"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1
		&& Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == RenamedKey);
	TestTrue(TEXT("Undo/Redo did not edit committed Collection items"), Collection->ContainsItem(ItemKey) && !Collection->ContainsItem(RenamedKey));

	Toolkit->ClearSlotSelectionForTesting(SlotName);
	TestTrue(TEXT("Actual clear-slot handler clears the default selection"), Session->GetStagedInstance()->GetSlotSelections().IsEmpty());
	UTEST_TRUE("Clear-slot handler owns its Undo transaction", GEditor->UndoTransaction());
	TestTrue(TEXT("One tile Undo restores the previous renamed selection"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1 && Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == RenamedKey);
	UTEST_TRUE("Clear-slot handler supports Redo", GEditor->RedoTransaction());
	TestTrue(TEXT("Clear-slot Redo clears the selected key"), Session->GetStagedInstance()->GetSlotSelections().IsEmpty());
	UTEST_TRUE("Real UI reselects the renamed default item", Toolkit->ActivateItemForTesting(RenamedKey));

	FInstancedPropertyBag Parameters;
	Parameters.AddProperty(TEXT("Count"), EPropertyBagPropertyType::Int32);
	UTEST_TRUE("UI parameter fixture accepts its value", Parameters.SetValueInt32(TEXT("Count"), 42) == EPropertyBagResult::Success);
	const FMetaHumanPaletteItemPath ParameterPath(RenamedKey);
	Toolkit->EditInstanceParametersForTesting(ParameterPath, Parameters);
	const auto EditedCount = Session->GetStagedInstance()->GetInstanceParameterOverrides(ParameterPath).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Real finished-parameter handler authors its override"), EditedCount.IsValid() && EditedCount.GetValue() == 42);
	UTEST_TRUE("Finished parameter handler owns its Undo transaction", GEditor->UndoTransaction());
	const auto PreviousCount = Session->GetStagedInstance()->GetInstanceParameterOverrides(ParameterPath).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("One parameter Undo restores the override carried through Variation"), PreviousCount.IsValid() && PreviousCount.GetValue() == 19);
	UTEST_TRUE("Parameter edit supports Redo", GEditor->RedoTransaction());
	const auto RedoneCount = Session->GetStagedInstance()->GetInstanceParameterOverrides(ParameterPath).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Parameter Redo restores its value"), RedoneCount.IsValid() && RedoneCount.GetValue() == 42);

	Toolkit->RefreshSharedCollectionPresentationForTesting();
	UTEST_TRUE("Real Delete transaction fixture selects the renamed tile", Toolkit->GetItemsViewForTesting()->SelectItemForTesting(RenamedKey));
	Toolkit->GetItemsViewForTesting()->DeleteSelectedItemForTesting();
	TestFalse(TEXT("Actual UI Delete removes the staged item"), Session->GetStagedCollection()->ContainsItem(RenamedKey));
	TestTrue(TEXT("Actual UI Delete removes default selection and override"), Session->GetStagedInstance()->GetSlotSelections().IsEmpty() && !Session->GetStagedInstance()->GetInstanceParameterOverrides(ParameterPath).IsValid());
	UTEST_TRUE("Actual UI Delete owns its Undo transaction", GEditor->UndoTransaction());
	TestTrue(TEXT("One Delete Undo restores the item and default selection atomically"), Session->GetStagedCollection()->ContainsItem(RenamedKey)
		&& Session->GetStagedInstance()->GetSlotSelections().Num() == 1 && Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == RenamedKey);
	const auto RestoredCount = Session->GetStagedInstance()->GetInstanceParameterOverrides(ParameterPath).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Delete Undo restores the item override"), RestoredCount.IsValid() && RestoredCount.GetValue() == 42);
	UTEST_TRUE("Actual UI Delete supports Redo", GEditor->RedoTransaction());
	TestFalse(TEXT("Delete Redo removes the item again"), Session->GetStagedCollection()->ContainsItem(RenamedKey));
	TestTrue(TEXT("Delete Redo removes selection and override again"), Session->GetStagedInstance()->GetSlotSelections().IsEmpty() && !Session->GetStagedInstance()->GetInstanceParameterOverrides(ParameterPath).IsValid());
	TestTrue(TEXT("UI Undo exercises never alter committed item authoring"), Collection->ContainsItem(ItemKey));

	UTEST_TRUE("Restore Delete before the actual drop regression", GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	Session->GetStagedCollection()->bAutoBuildForPreview = true;
	UTEST_TRUE("Real principal asset drop is handled while preview building is disabled", Toolkit->GetItemsViewForTesting()->DropAssetForTesting(Principal, SlotName));
	TestEqual(TEXT("Real drop adds an item"), Session->GetStagedCollection()->GetItems().Num(), 2);
	UTEST_TRUE("Real drop owns its Undo transaction", GEditor->UndoTransaction());
	TestEqual(TEXT("One drop Undo removes the added item"), Session->GetStagedCollection()->GetItems().Num(), 1);
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	BuildStatus = EMetaHumanBuildStatus::Failed;
	Session->GetStagedCollection()->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Status)
	{
		BuildStatus = Status;
	}));
	UTEST_TRUE("A later preview build succeeds after drop Undo", BuildStatus == EMetaHumanBuildStatus::Succeeded);
	Toolkit->CompleteDeferredSelectionsForTesting();
	TestTrue(TEXT("Undone drop cannot apply a queued missing-item selection"), Session->GetStagedInstance()->GetSlotSelections().Num() == 1 && Session->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == RenamedKey);
	UTEST_TRUE("Dropped item remains the next Redo after stale queue processing", GEditor->RedoTransaction());
	TestEqual(TEXT("Drop Redo restores the item"), Session->GetStagedCollection()->GetItems().Num(), 2);
	TestTrue(TEXT("Drop authoring Undo/Redo does not modify committed contents"), Collection->GetItems().Num() == 1);

	// Standalone Auto Apply must transact the committed Instance, not conflict with its own staged snapshot.
	UMetaHumanInstance* Standalone = NewObject<UMetaHumanInstance>(Package, TEXT("AutoApplyInstance"), RF_Public | RF_Standalone);
	Standalone->SetMetaHumanCollection(Collection);
	UMetaHumanCharacterPaletteAssetEditor* InstanceEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	InstanceEditor->SetObjectToEdit(Standalone);
	AddExpectedError(TEXT("Failed to assemble MetaHuman Instance"), EAutomationExpectedErrorFlags::Contains, 3, false);
	InstanceEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* InstanceToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(InstanceEditor->GetToolkitForTesting());
	UMetaHumanInstanceSessionHandle* InstanceSession = OpenTestInstanceSession(Subsystem, Standalone);
	ON_SCOPE_EXIT
	{
		InstanceToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
		Subsystem->ReleaseInstanceSession(Standalone, true);
	};
	UTEST_TRUE("Actual standalone tile activation Auto Applies", InstanceToolkit->ActivateItemForTesting(ItemKey));
	TestTrue(TEXT("Standalone selection reaches committed asset"), Standalone->GetSlotSelections().Num() == 1 && Standalone->GetSlotSelections()[0].SelectedItem == ItemKey);
	UTEST_TRUE("Auto Applied selection supports one Undo", GEditor->UndoTransaction());
	TestTrue(TEXT("Auto Apply Undo restores both committed and staged selections without conflict"), Standalone->GetSlotSelections().IsEmpty() && InstanceSession->GetStagedInstance()->GetSlotSelections().IsEmpty() && !InstanceSession->HasUndoConflict());
	UTEST_TRUE("Auto Applied selection supports Redo", GEditor->RedoTransaction());
	TestTrue(TEXT("Auto Apply Redo restores committed and staged selected key"), Standalone->GetSlotSelections().Num() == 1 && Standalone->GetSlotSelections()[0].SelectedItem == ItemKey
		&& InstanceSession->GetStagedInstance()->GetSlotSelections().Num() == 1 && InstanceSession->GetStagedInstance()->GetSlotSelections()[0].SelectedItem == ItemKey && !InstanceSession->HasUndoConflict());
	InstanceToolkit->EditInstanceParametersForTesting(FMetaHumanPaletteItemPath(), Parameters);
	const auto AutoAppliedCount = Standalone->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath()).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Real parameter handler Auto Applies to committed Instance"), AutoAppliedCount.IsValid() && AutoAppliedCount.GetValue() == 42);
	UTEST_TRUE("Auto Applied parameters support one Undo", GEditor->UndoTransaction());
	TestFalse(TEXT("Auto Apply parameter Undo removes committed override"), Standalone->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath()).IsValid());
	TestFalse(TEXT("Auto Apply parameter Undo does not create a workspace conflict"), InstanceSession->HasUndoConflict());
	UTEST_TRUE("Auto Applied parameters support Redo", GEditor->RedoTransaction());
	const auto AutoRedoneCount = Standalone->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath()).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Auto Apply parameter Redo restores committed value"), AutoRedoneCount.IsValid() && AutoRedoneCount.GetValue() == 42);

	// Auto Apply also covers the user's edits made outside the editor, but never an agent's.
	UTEST_TRUE("Replace Item with Auto Apply reports the replacement as applied",
		UE::MetaHuman::StageInstanceSlotSelectionReplacement(InstanceSession->GetSession(), {}) == UE::MetaHuman::EInstanceReplacementResult::Applied);
	TestTrue(TEXT("Replace Item reaches the committed Instance through Auto Apply"), Standalone->GetSlotSelections().IsEmpty() && !InstanceSession->HasUnappliedEdits());
	UTEST_TRUE("Auto Applied replacement supports one Undo", GEditor->UndoTransaction());
	TestTrue(TEXT("One Undo restores the committed and staged selections without conflict"), Standalone->GetSlotSelections().Num() == 1
		&& InstanceSession->GetStagedInstance()->GetSlotSelections().Num() == 1 && !InstanceSession->HasUnappliedEdits() && !InstanceSession->HasUndoConflict());
	UMetaHumanInstanceSessionHandle* AgentSession = Subsystem->OpenInstanceSession(Standalone, TEXT("AutoApplyAgent"));
	UTEST_TRUE("Agent stages a replacement", AgentSession && AgentSession->ReplaceSlotSelections({}));
	TestTrue(TEXT("Auto Apply leaves an agent's edit for review"), Standalone->GetSlotSelections().Num() == 1 && InstanceSession->HasUnappliedEdits() && AgentSession->IsOpen());
	UTEST_TRUE("Agent discards its replacement", AgentSession->DiscardChanges(false));
	TestTrue(TEXT("Variation editing has not changed committed default selection"), Collection->K2_GetDefaultInstance()->GetSlotSelections().IsEmpty());
	TestTrue(TEXT("Toolbar Apply commits the renamed item and matching default selection"), Toolkit->GetToolkitCommands()->ExecuteAction(ApplyCommand));
	TestTrue(TEXT("Committed item and default selection use the same renamed key"), Collection->ContainsItem(RenamedKey)
		&& Collection->K2_GetDefaultInstance()->GetSlotSelections().Num() == 1 && Collection->K2_GetDefaultInstance()->GetSlotSelections()[0].SelectedItem == RenamedKey);
	TestTrue(TEXT("Collection rename Apply does not rewrite a standalone Instance's authoring"), Standalone->GetSlotSelections().Num() == 1
		&& Standalone->GetSlotSelections()[0].SelectedItem == ItemKey);

	// Native path-remap contract: nested data need not be authorable through the root-only tile UI.
	UMetaHumanInstance* PathFixture = NewObject<UMetaHumanInstance>();
	PathFixture->SetMetaHumanCollection(Session->GetStagedCollection());
	FMetaHumanPaletteItemKey ChildKey = ItemKey;
	ChildKey.Variation = TEXT("NestedChild");
	FMetaHumanPaletteItemKey UnrelatedKey = ItemKey;
	UnrelatedKey.Variation = TEXT("UnrelatedRoot");
	const FMetaHumanPaletteItemPath OldParent(ItemKey);
	const FMetaHumanPaletteItemPath NewParent(RenamedKey);
	const FMetaHumanPaletteItemPath OldChild(OldParent, ChildKey);
	const FMetaHumanPaletteItemPath NewChild(NewParent, ChildKey);
	const FMetaHumanPaletteItemPath UnrelatedParent(UnrelatedKey);
	PathFixture->SetSingleSlotSelection(TEXT("Root"), ItemKey);
	PathFixture->SetSingleSlotSelection(OldChild, TEXT("Nested"), ItemKey);
	PathFixture->SetSingleSlotSelection(UnrelatedParent, TEXT("Unrelated"), ItemKey);
	PathFixture->OverrideInstanceParameters(OldChild, RenameParameters);
	PathFixture->OverrideInstanceParameters(NewChild, Parameters);
	PathFixture->OverrideInstanceParameters(UnrelatedParent, Parameters);
	PathFixture->OverrideInstanceParameters(FMetaHumanPaletteItemPath::Collection, Parameters);
	TestTrue(TEXT("Native root rename remaps its dependent paths"), PathFixture->TryRemapRootItemKey(ItemKey, RenamedKey));
	const TArray<FMetaHumanPipelineSlotSelection> RemappedSelections = PathFixture->GetSlotSelections();
	TestTrue(TEXT("Root rename preserves all selections and remaps only the root occurrence"), RemappedSelections.Num() == 3
		&& RemappedSelections[0].SelectedItem == RenamedKey && RemappedSelections[1].ParentItemPath == NewChild
		&& RemappedSelections[1].SelectedItem == ItemKey && RemappedSelections[2].ParentItemPath == UnrelatedParent
		&& RemappedSelections[2].SelectedItem == ItemKey);
	const auto NestedCount = PathFixture->GetInstanceParameterOverrides(NewChild).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Native root rename carries descendant override values"), NestedCount.IsValid() && NestedCount.GetValue() == 19
		&& !PathFixture->GetInstanceParameterOverrides(OldChild).IsValid());
	const auto UnrelatedCount = PathFixture->GetInstanceParameterOverrides(UnrelatedParent).GetValueInt32(TEXT("Count"));
	const auto CollectionCount = PathFixture->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath::Collection).GetValueInt32(TEXT("Count"));
	TestTrue(TEXT("Native root rename preserves unrelated and Collection overrides"), UnrelatedCount.IsValid() && UnrelatedCount.GetValue() == 42
		&& CollectionCount.IsValid() && CollectionCount.GetValue() == 42);
	TestFalse(TEXT("A repeated rename without old references is a no-op"), PathFixture->TryRemapRootItemKey(ItemKey, RenamedKey));

	UMetaHumanCollection* CallbackCollection = NewObject<UMetaHumanCollection>(Package, TEXT("CallbackCollection"), RF_Public | RF_Standalone);
	CallbackCollection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* CallbackPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(CallbackCollection->GetMutablePipeline());
	CallbackPipeline->SetPersistentSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(CallbackPipeline->GetMutableEditorPipeline())->SetPersistentSpecification(Specs.EditorSpec);
	FMetaHumanPaletteItemKey CallbackOldKey;
	UTEST_TRUE("Callback fixture accepts its principal", CallbackCollection->TryAddItemFromPrincipalAsset(SlotName, Principal, CallbackOldKey));
	CallbackCollection->GetMutableDefaultInstance()->SetSingleSlotSelection(SlotName, CallbackOldKey);
	UMetaHumanCollectionSessionHandle* CallbackSession = OpenTestCollectionSession(Subsystem, CallbackCollection);
	FMetaHumanCharacterPaletteItem CallbackItem;
	UTEST_TRUE("Callback fixture exposes its staged item", CallbackSession->GetStagedCollection()->TryFindItem(CallbackOldKey, CallbackItem));
	CallbackItem.Variation = TEXT("AppliedDuringNotification");
	const FMetaHumanPaletteItemKey CallbackNewKey = CallbackItem.GetItemKey();
	int32 CallbackApplyCount = 0;
	bool bCallbackApplied = false;
	const FDelegateHandle CallbackHandle = CallbackSession->GetSession()->OnSessionChanged.AddLambda([&CallbackApplyCount, &bCallbackApplied, CallbackSession]()
	{
		++CallbackApplyCount;
		if (CallbackApplyCount == 1)
		{
			bCallbackApplied = CallbackSession->ApplyChanges();
		}
	});
	TestTrue(TEXT("Selected-item rename accepts synchronous subscriber Apply"), CallbackSession->UpdateItem(CallbackOldKey, CallbackItem));
	CallbackSession->GetSession()->OnSessionChanged.Remove(CallbackHandle);
	TestTrue(TEXT("Rename subscriber applies exactly once without phantom dirtiness"), bCallbackApplied && CallbackApplyCount == 1 && !CallbackSession->HasUnappliedEdits());
	TestTrue(TEXT("Subscriber Apply commits the whole item/default-selection rename"), CallbackCollection->ContainsItem(CallbackNewKey)
		&& CallbackCollection->K2_GetDefaultInstance()->GetSlotSelections().Num() == 1
		&& CallbackCollection->K2_GetDefaultInstance()->GetSlotSelections()[0].SelectedItem == CallbackNewKey);
	Subsystem->ReleaseCollectionSession(CallbackCollection, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionOpenEditorSessionTest,
	"MetaHuman.Creator.Collection.OpenEditorSession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionOpenEditorSessionTest::RunTest(const FString& InParams)
{
	const auto FindAssetEditorHandle = [](const UMetaHumanEditingSessionBase* Session, const UMetaHumanSessionHandleBase* TestHandle) -> UMetaHumanSessionHandleBase*
	{
		for (UMetaHumanSessionHandleBase* Handle : Session->GetOpenHandles())
		{
			if (Handle != TestHandle && Handle->GetClientKind() == EMetaHumanSessionClientKind::Interactive)
			{
				return Handle;
			}
		}
		return nullptr;
	};

	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanOpenEditorSession_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollectionFactory* Factory = NewObject<UMetaHumanCollectionFactory>();
	UMetaHumanCollection* Collection = CastChecked<UMetaHumanCollection>(Factory->FactoryCreateNew(
		UMetaHumanCollection::StaticClass(), Package, TEXT("Collection"), RF_Public | RF_Standalone, nullptr, GWarn));
	Collection->bAutoBuildForPreview = false;
	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone);
	Instance->SetMetaHumanCollection(Collection);
	UMetaHumanCollectionEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	// Instantiate the real asset editor directly: transient test assets are not asset-registry entries.
	UMetaHumanCharacterPaletteAssetEditor* CollectionEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	CollectionEditor->SetObjectToEdit(Collection);
	CollectionEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* CollectionToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(CollectionEditor->GetToolkitForTesting());
	UMetaHumanCollectionSessionHandle* CollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	TStrongObjectPtr<UMetaHumanSessionHandleBase> CollectionEditorHandle(FindAssetEditorHandle(CollectionSession->GetSession(), CollectionSession));
	UTEST_NOT_NULL("Collection toolkit opened its own interactive handle", CollectionEditorHandle.Get());
	TestTrue(TEXT("Collection Details edit the shared staged object"), CollectionToolkit->GetDetailsObjectForTesting() == CollectionSession->GetStagedCollection());
	TestFalse(TEXT("Collection Apply starts disabled"), IsApplyCommandEnabled(CollectionToolkit));
	EditingSubsystem->OpenCollectionSession(Collection, TEXT("ScriptTest"))->Close();
	TestTrue(TEXT("Closing a script handle keeps the editor's shared Collection session"), CollectionSession->IsOpen() && CollectionSession->GetSession()->IsActive());
	const FProperty* UnpackPathProperty = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackFolderPath));
	const FProperty* UnpackModeProperty = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackPathMode));
	TestTrue(TEXT("Unpack settings share direct-commit classification"),
		UMetaHumanCollectionEditingSession::IsDirectCollectionSetting(UnpackPathProperty)
		&& UMetaHumanCollectionEditingSession::IsDirectCollectionSetting(UnpackModeProperty));
	if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get(); Python && Python->IsPythonAvailable())
	{
		FPythonCommandEx PythonCommand;
		PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		PythonCommand.Command = FString::Printf(TEXT("import unreal\ncollection = unreal.load_object(None, '%s')\nsession = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_collection_session(collection, 'PythonTest')\nassert session is not None\nsession.get_staged_collection().set_editor_property('unpack_folder_path', 'StagedByPython')\n"), *Collection->GetPathName());
		if (!TestTrue(TEXT("Python edits the same Collection session while its editor is open"), Python->ExecPythonCommandEx(PythonCommand)))
		{
			AddError(PythonCommand.CommandResult);
		}
	}
	else
	{
		CollectionSession->GetStagedCollection()->UnpackFolderPath = TEXT("StagedByPython");
		FPropertyChangedEvent UnpackPathEvent(const_cast<FProperty*>(UnpackPathProperty));
		CollectionSession->GetStagedCollection()->PostEditChangeProperty(UnpackPathEvent);
	}
	TestEqual(TEXT("Open editor sees the edited unpack setting"), CollectionSession->GetStagedCollection()->UnpackFolderPath, FString(TEXT("StagedByPython")));
	TestEqual(TEXT("Unpack edit commits directly without Apply"), Collection->UnpackFolderPath, FString(TEXT("StagedByPython")));
	TestTrue(TEXT("Direct unpack edit marks the committed package dirty"), Package->IsDirty());
	TestFalse(TEXT("Unpack-only edit leaves Collection Apply disabled"), IsApplyCommandEnabled(CollectionToolkit));
	if (UnpackModeProperty)
	{
		CollectionSession->GetStagedCollection()->UnpackPathMode = EMetaHumanCharacterUnpackPathMode::Absolute;
		FPropertyChangedEvent UnpackModeEvent(const_cast<FProperty*>(UnpackModeProperty));
		CollectionSession->GetStagedCollection()->PostEditChangeProperty(UnpackModeEvent);
		TestTrue(TEXT("Unpack mode also commits without Apply"), Collection->UnpackPathMode == EMetaHumanCharacterUnpackPathMode::Absolute);
		TestFalse(TEXT("Unpack mode leaves Collection Apply disabled"), IsApplyCommandEnabled(CollectionToolkit));
	}
	UMetaHumanCollection* UndoStagedCollection = CollectionSession->GetStagedCollection();
	TestTrue(TEXT("Actual Details unpack-path edit succeeds"), SetDetailsPropertyValue(CollectionToolkit, EDetailsPanel::Asset,
		GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackFolderPath), FString(TEXT("UndoDirectSetting"))));
	TestEqual(TEXT("Transactional unpack change commits immediately"), Collection->UnpackFolderPath, FString(TEXT("UndoDirectSetting")));
	TestTrue(TEXT("Unpack preference can be undone"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo restores committed unpack preference"), Collection->UnpackFolderPath, FString(TEXT("StagedByPython")));
	TestEqual(TEXT("Undo restores staged unpack preference"), UndoStagedCollection->UnpackFolderPath, Collection->UnpackFolderPath);
	TestFalse(TEXT("Unpack-only undo does not enable Apply"), IsApplyCommandEnabled(CollectionToolkit));
	TestTrue(TEXT("Unpack preference can be redone"), GEditor->RedoTransaction());
	TestEqual(TEXT("Redo restores committed unpack preference"), Collection->UnpackFolderPath, FString(TEXT("UndoDirectSetting")));
	TestEqual(TEXT("Redo restores staged unpack preference"), UndoStagedCollection->UnpackFolderPath, Collection->UnpackFolderPath);
	TestFalse(TEXT("Unpack-only redo does not enable Apply"), IsApplyCommandEnabled(CollectionToolkit));
	TestTrue(TEXT("Restore unpack preference for remaining checks"), GEditor->UndoTransaction());
	const TSharedPtr<FUICommandInfo> ApplyCommand = FMetaHumanCharacterPaletteEditorCommands::Get().Apply;
	TestFalse(TEXT("Unpack-only edit leaves toolbar Apply disabled"), CollectionToolkit->GetToolkitCommands()->CanExecuteAction(ApplyCommand.ToSharedRef()));
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> ScriptCollectionHandle(
		EditingSubsystem->OpenCollectionSession(Collection, TEXT("RefreshRegression")));
	UMetaHumanCollectionEditingSession* SharedCollectionSession = ScriptCollectionHandle->GetSession();
	UMetaHumanCollection* SharedStagedCollection = ScriptCollectionHandle->GetStagedCollection();
	ScriptCollectionHandle->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* SharedStagedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(ScriptCollectionHandle->GetStagedPipeline());
	FTestSpecPair RefreshSpecs = MakeSpecPair();
	SharedStagedPipeline->SetPersistentSpecification(RefreshSpecs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(SharedStagedPipeline->GetMutableEditorPipeline())->SetSpecification(RefreshSpecs.EditorSpec);
	SharedStagedPipeline->EditingSafetyValues = { 578499 };
	ScriptCollectionHandle->NotifyStagedCollectionModified();
	TestTrue(TEXT("Script client has a valid unapplied Collection edit"), ScriptCollectionHandle->HasUnappliedEdits());
	TestNull(TEXT("Staged pipeline edit has not been applied to the source Collection"), Collection->GetMutablePipeline());
	TestTrue(TEXT("Editor refresh closes without a modal prompt"), CollectionToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested));
	TestFalse(TEXT("Refresh closes the toolkit's own interactive handle"), CollectionEditorHandle->IsOpen());
	TestTrue(TEXT("Refresh preserves the test's separate interactive client"), CollectionSession->IsOpen());
	TestTrue(TEXT("Refresh preserves the other open script client and shared session"),
		ScriptCollectionHandle->IsOpen() && ScriptCollectionHandle->GetSession() == SharedCollectionSession && SharedCollectionSession->IsActive());
	TestTrue(TEXT("Refresh preserves the exact staged Collection and edit value"),
		ScriptCollectionHandle->GetStagedCollection() == SharedStagedCollection
		&& CastChecked<UMetaHumanCharacterTestPipeline>(ScriptCollectionHandle->GetStagedPipeline())->EditingSafetyValues == TArray<int32>{ 578499 });
	TestTrue(TEXT("Refresh does not apply or discard the script client's edit"), ScriptCollectionHandle->HasUnappliedEdits()
		&& Collection->GetMutablePipeline() == nullptr && ScriptCollectionHandle->GetStagedCollection() == SharedStagedCollection);
	TestEqual(TEXT("Closing the editor preserves the direct unpack setting"), Collection->UnpackFolderPath, FString(TEXT("StagedByPython")));

	UMetaHumanCharacterPaletteAssetEditor* ReopenedCollectionEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	ReopenedCollectionEditor->SetObjectToEdit(Collection);
	ReopenedCollectionEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* ReopenedCollectionToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(ReopenedCollectionEditor->GetToolkitForTesting());
	UMetaHumanCollectionSessionHandle* ReopenedCollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	TestTrue(TEXT("Reopened Collection editor reuses the dirty script session and staging"),
		ReopenedCollectionToolkit->GetDetailsObjectForTesting() == SharedStagedCollection
		&& ReopenedCollectionSession->GetSession() == SharedCollectionSession
		&& CastChecked<UMetaHumanCharacterTestPipeline>(ReopenedCollectionSession->GetStagedPipeline())->EditingSafetyValues == TArray<int32>{ 578499 });
	TestTrue(TEXT("Reopened Collection editor closes without prompting"), ReopenedCollectionToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested));
	EditingSubsystem->ReleaseCollectionSession(Collection, true);
	TestFalse(TEXT("Explicit force cleanup still closes retained script clients"), ScriptCollectionHandle->IsOpen());
	ScriptCollectionHandle.Reset();

	// A missing pipeline forces the real toolbar Apply through the failed-build path without opening a modal.
	UMetaHumanCharacterPaletteAssetEditor* ApplyingCollectionEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	ApplyingCollectionEditor->SetObjectToEdit(Collection);
	ApplyingCollectionEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* ApplyingCollectionToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(ApplyingCollectionEditor->GetToolkitForTesting());
	UMetaHumanCollectionSessionHandle* ApplyingCollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	Collection->UnpackFolderPath = TEXT("DirectAfterOpen");
	FPropertyChangedEvent CommittedUnpackEvent(const_cast<FProperty*>(UnpackPathProperty));
	Collection->PostEditChangeProperty(CommittedUnpackEvent);
	TestEqual(TEXT("Direct committed edit resynchronizes an open editor's Details object"),
		ApplyingCollectionSession->GetStagedCollection()->UnpackFolderPath, FString(TEXT("DirectAfterOpen")));
	ApplyingCollectionSession->GetStagedCollection()->UnpackFolderPath = TEXT("StalePreviewSetting");
	ApplyingCollectionSession->NotifyStagedCollectionModified();
	TestTrue(TEXT("Collection toolbar Apply is enabled for a build-affecting edit"), ApplyingCollectionToolkit->GetToolkitCommands()->CanExecuteAction(ApplyCommand.ToSharedRef()));
	// The toolbar reports the session's reason, not a generic failure.
	AddExpectedError(TEXT("MetaHuman Collection Production build failed"), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("Collection toolbar Apply executes"), ApplyingCollectionToolkit->GetToolkitCommands()->ExecuteAction(ApplyCommand.ToSharedRef()));
	TestTrue(TEXT("Failed Collection build retains toolbar retry state"), IsApplyCommandEnabled(ApplyingCollectionToolkit));
	TestTrue(TEXT("Failed toolbar Apply leaves committed Collection unbuilt"), !Collection->GetBuiltData().IsValid());
	TestEqual(TEXT("Failed toolbar Apply preserves the newer direct unpack setting"), Collection->UnpackFolderPath, FString(TEXT("DirectAfterOpen")));
	TestEqual(TEXT("Failed toolbar Apply resynchronizes the stale preview setting"), ApplyingCollectionSession->GetStagedCollection()->UnpackFolderPath, FString(TEXT("DirectAfterOpen")));
	ApplyingCollectionToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
	EditingSubsystem->ReleaseCollectionSession(Collection, true);

	UMetaHumanCharacterPaletteAssetEditor* InstanceEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	InstanceEditor->SetObjectToEdit(Instance);
	InstanceEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* InstanceToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(InstanceEditor->GetToolkitForTesting());
	UMetaHumanInstanceSessionHandle* InstanceSession = OpenTestInstanceSession(EditingSubsystem, Instance);
	TStrongObjectPtr<UMetaHumanSessionHandleBase> InstanceEditorHandle(FindAssetEditorHandle(InstanceSession->GetSession(), InstanceSession));
	UTEST_NOT_NULL("Instance toolkit opened its own interactive handle", InstanceEditorHandle.Get());
	TestTrue(TEXT("Instance Details edit the shared staged object"), InstanceToolkit->GetDetailsObjectForTesting() == InstanceSession->GetStagedInstance());
	TestFalse(TEXT("Instance Apply starts disabled"), IsApplyCommandEnabled(InstanceToolkit));
	EditingSubsystem->OpenInstanceSession(Instance, TEXT("ScriptTest"))->Close();
	TestTrue(TEXT("Closing a script handle keeps the editor's shared Instance session"), InstanceSession->IsOpen() && InstanceSession->GetSession()->IsActive());
	const FProperty* CookBehaviorProperty = FindFProperty<FProperty>(UMetaHumanInstance::StaticClass(), TEXT("ShouldCookAsAssembled"));
	if (!TestNotNull(TEXT("Instance exposes its cook behavior for Details editing"), CookBehaviorProperty))
	{
		InstanceToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
		EditingSubsystem->ReleaseInstanceSession(Instance, true);
		return false;
	}
	const uint8 PreviousCookBehavior = *CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(Instance);
	if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get(); Python && Python->IsPythonAvailable())
	{
		FPythonCommandEx PythonCommand;
		PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		PythonCommand.Command = FString::Printf(TEXT("import unreal\ninstance = unreal.load_object(None, '%s')\nsession = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_instance_session(instance, 'PythonTest')\nassert session is not None\nsession.get_staged_instance().set_editor_property('should_cook_as_assembled', unreal.MetaHumanInstanceCookBehavior.NO)\nassert session.has_unapplied_edits()\n"), *Instance->GetPathName());
		if (!TestTrue(TEXT("Python edits the same Instance session while its editor is open"), Python->ExecPythonCommandEx(PythonCommand)))
		{
			AddError(PythonCommand.CommandResult);
		}
	}
	else
	{
		TestTrue(TEXT("Native Details edit changes the staged Instance"), SetDetailsPropertyValue<uint8>(InstanceToolkit, EDetailsPanel::Asset,
			CookBehaviorProperty->GetFName(), static_cast<uint8>(EMetaHumanInstanceCookBehavior::No)));
	}
	TestTrue(TEXT("The staged Instance edit enables Apply"), IsApplyCommandEnabled(InstanceToolkit));
	TestTrue(TEXT("Actual Instance toolbar command becomes enabled"), InstanceToolkit->GetToolkitCommands()->CanExecuteAction(ApplyCommand.ToSharedRef()));
	TestTrue(TEXT("Instance Apply executes the actual editor command"), InstanceToolkit->GetToolkitCommands()->ExecuteAction(ApplyCommand.ToSharedRef()));
	TestFalse(TEXT("Instance Apply resets its toolbar state"), IsApplyCommandEnabled(InstanceToolkit));
	TestFalse(TEXT("Actual Instance toolbar command disables after Apply"), InstanceToolkit->GetToolkitCommands()->CanExecuteAction(ApplyCommand.ToSharedRef()));
	TestTrue(TEXT("Instance Details remain bound to staged edits after Apply"), InstanceToolkit->GetDetailsObjectForTesting() == InstanceSession->GetStagedInstance());
	TestEqual(TEXT("Instance Apply commits cook behavior"),
		*CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(Instance), static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	TestTrue(TEXT("The test changed the original cook behavior"), PreviousCookBehavior != static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	UMetaHumanInstance* UndoStagedInstance = InstanceSession->GetStagedInstance();
	TestTrue(TEXT("Actual Details cook-behavior edit succeeds"), SetDetailsPropertyValue<uint8>(InstanceToolkit, EDetailsPanel::Asset,
		CookBehaviorProperty->GetFName(), PreviousCookBehavior));
	TestTrue(TEXT("Transactional Instance edit applies"), InstanceToolkit->GetToolkitCommands()->ExecuteAction(ApplyCommand.ToSharedRef()));
	TestFalse(TEXT("Transactional Instance Apply clears toolbar state"), IsApplyCommandEnabled(InstanceToolkit));
	// Apply is its own undoable step: the first Undo reverses the Apply, the second the Details edit.
	TestTrue(TEXT("Instance Apply can be undone"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undoing Apply restores the committed cook behavior"),
		*CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(Instance), static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	TestEqual(TEXT("Undoing Apply keeps the edit in staging"),
		*CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(UndoStagedInstance), PreviousCookBehavior);
	TestTrue(TEXT("Undoing Apply enables toolbar Apply without a conflict"), IsApplyCommandEnabled(InstanceToolkit) && !InstanceSession->HasUndoConflict());
	TestTrue(TEXT("Staged Instance edit can be undone"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo restores staged cook behavior"),
		*CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(UndoStagedInstance), static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	TestFalse(TEXT("Undoing the only edit leaves nothing to apply"), IsApplyCommandEnabled(InstanceToolkit));
	TestTrue(TEXT("Staged Instance edit can be redone"), GEditor->RedoTransaction());
	TestEqual(TEXT("Redo restores staged Instance edit"), *CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(UndoStagedInstance), PreviousCookBehavior);
	TestTrue(TEXT("Instance Apply can be redone"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redoing Apply commits the edit again"), *CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(Instance) == PreviousCookBehavior
		&& !IsApplyCommandEnabled(InstanceToolkit));
	TStrongObjectPtr<UMetaHumanInstanceSessionHandle> ScriptInstanceHandle(
		EditingSubsystem->OpenInstanceSession(Instance, TEXT("RefreshRegression")));
	UMetaHumanInstanceEditingSession* SharedInstanceSession = ScriptInstanceHandle->GetSession();
	UMetaHumanInstance* SharedStagedInstance = ScriptInstanceHandle->GetStagedInstance();
	*CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(SharedStagedInstance) = static_cast<uint8>(EMetaHumanInstanceCookBehavior::No);
	ScriptInstanceHandle->NotifyStagedInstanceModified();
	TestTrue(TEXT("Script client has a valid unapplied standalone Instance edit"), ScriptInstanceHandle->HasUnappliedEdits());
	TestTrue(TEXT("Standalone staged edit has not been applied to the source Instance"),
		*CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(Instance) == PreviousCookBehavior);
	TestTrue(TEXT("Editor refresh closes the Instance without prompting"), InstanceToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested));
	TestFalse(TEXT("Refresh closes the toolkit's own interactive Instance handle"), InstanceEditorHandle->IsOpen());
	TestTrue(TEXT("Refresh preserves the test's separate interactive Instance client"), InstanceSession->IsOpen());
	TestTrue(TEXT("Refresh preserves the other open script client and shared Instance session"),
		ScriptInstanceHandle->IsOpen() && ScriptInstanceHandle->GetSession() == SharedInstanceSession && SharedInstanceSession->IsActive());
	TestTrue(TEXT("Refresh preserves the exact staged Instance and edited value"),
		ScriptInstanceHandle->GetStagedInstance() == SharedStagedInstance
		&& *CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(SharedStagedInstance) == static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	TestTrue(TEXT("Refresh does not apply or discard the script client's edit"),
		ScriptInstanceHandle->HasUnappliedEdits() && *CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(Instance) == PreviousCookBehavior);

	UMetaHumanCharacterPaletteAssetEditor* ReopenedInstanceEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>();
	ReopenedInstanceEditor->SetObjectToEdit(Instance);
	ReopenedInstanceEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* ReopenedInstanceToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(ReopenedInstanceEditor->GetToolkitForTesting());
	UMetaHumanInstanceSessionHandle* ReopenedInstanceSession = OpenTestInstanceSession(EditingSubsystem, Instance);
	TestTrue(TEXT("Reopened Instance editor reuses the dirty script session and staging"),
		ReopenedInstanceToolkit->GetDetailsObjectForTesting() == SharedStagedInstance
		&& ReopenedInstanceSession->GetSession() == SharedInstanceSession
		&& *CookBehaviorProperty->ContainerPtrToValuePtr<uint8>(ReopenedInstanceSession->GetStagedInstance()) == static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	TestTrue(TEXT("Reopened Instance editor closes without prompting"), ReopenedInstanceToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested));
	EditingSubsystem->ReleaseInstanceSession(Instance, true);
	TestFalse(TEXT("Explicit force cleanup still closes retained Instance script clients"), ScriptInstanceHandle->IsOpen());
	ScriptInstanceHandle.Reset();
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionItemPresentationTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.ItemPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionItemPresentationTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanItemPresentation_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* Session = OpenTestCollectionSession(EditingSubsystem, Collection);
	ON_SCOPE_EXIT
	{
		EditingSubsystem->ReleaseCollectionSession(Collection, true);
	};
	Session->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline());
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("PresentationSlot"));
	Specs.AddSlot(SlotName);
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UStaticMesh::StaticClass());
	Pipeline->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);
	const FMetaHumanPaletteItemKey ItemKey = Session->AddPrincipalAsset(SlotName, FSoftObjectPath(NewObject<UStaticMesh>()));
	const FMetaHumanPaletteItemKey OtherItemKey = Session->AddPrincipalAsset(SlotName, FSoftObjectPath(NewObject<UStaticMesh>()));
	if (!TestFalse(TEXT("Presentation fixture has an item"), ItemKey.IsNull())
		|| !TestTrue(TEXT("Presentation fixture builds for Production"), Session->ApplyChanges()))
	{
		return false;
	}
	// The mock pipeline's specification is transient and must be rebound after Apply duplicates it.
	CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline())->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Collection->GetMutablePipeline()->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Session->GetStagedPipeline()->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);
	UMetaHumanCharacterPaletteAssetEditor* AssetEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>(GEditor->GetEditorSubsystem<UAssetEditorSubsystem>());
	AssetEditor->SetObjectToEdit(Collection);
	AddExpectedError(TEXT("Failed to assemble MetaHuman Instance"), EAutomationExpectedErrorFlags::Contains, 2, false);
	AssetEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* Toolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(AssetEditor->GetToolkitForTesting());
	if (!TestNotNull(TEXT("Presentation fixture opens the real toolkit"), Toolkit))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Toolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
		EditingSubsystem->ReleaseCollectionSession(Collection, true);
	};
	if (!TestTrue(TEXT("A real item tile can be selected"), Toolkit->GetItemsViewForTesting()->SelectItemForTesting(ItemKey)))
	{
		return false;
	}
	Toolkit->GetItemsViewForTesting()->SetSlotFilterForTesting(SlotName);
	UMetaHumanCollection* StagedCollection = Session->GetStagedCollection();
	EMetaHumanBuildStatus PreviewBuildStatus = EMetaHumanBuildStatus::Failed;
	StagedCollection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete::CreateLambda(
		[&PreviewBuildStatus](EMetaHumanBuildStatus Status)
		{
			PreviewBuildStatus = Status;
		}));
	TestTrue(TEXT("Presentation fixture has valid preview output"), PreviewBuildStatus == EMetaHumanBuildStatus::Succeeded && StagedCollection->GetBuiltData().IsValid());
	TestFalse(TEXT("Building the shared staging satisfies the editor's preview build request"), Toolkit->DoesPreviewNeedBuildForTesting());
	FScopedAssemblyFailureCounter AssemblyRequests;
	int32 BuildInvalidations = 0;
	int32 AuthoringNotifications = 0;
	const FDelegateHandle BuildHandle = Session->GetSession()->OnCollectionBuildInvalidated.AddLambda([&BuildInvalidations]()
	{
		++BuildInvalidations;
	});
	const FDelegateHandle AuthoringHandle = Session->GetSession()->OnSessionChanged.AddLambda([&AuthoringNotifications]()
	{
		++AuthoringNotifications;
	});
	ON_SCOPE_EXIT
	{
		Session->GetSession()->OnCollectionBuildInvalidated.Remove(BuildHandle);
		Session->GetSession()->OnSessionChanged.Remove(AuthoringHandle);
	};
	FMetaHumanCharacterPaletteItem Item;
	TestTrue(TEXT("Selected item is available from shared staging"), StagedCollection->TryFindItem(ItemKey, Item));
	Item.DisplayName = FText::FromString(TEXT("Renamed from shared session"));
	TestTrue(TEXT("External session can change an item's cosmetic properties"), Session->UpdateItem(ItemKey, Item));
	TestTrue(TEXT("Cosmetic session edit enables Apply without requesting a preview build"), IsApplyCommandEnabled(Toolkit) && !Toolkit->DoesPreviewNeedBuildForTesting());
	TestTrue(TEXT("Cosmetic update retains preview and committed Production output"), StagedCollection->GetBuiltData().IsValid() && Collection->GetBuiltData().IsValid());
	TestEqual(TEXT("Cosmetic update emits no build-invalidating notification"), BuildInvalidations, 0);
	const int32 NotificationsBeforeNoOp = AuthoringNotifications;
	TestTrue(TEXT("Updating an unchanged item succeeds without another notification"), Session->UpdateItem(ItemKey, Item));
	TestEqual(TEXT("Unchanged item update emits no dirty notification"), AuthoringNotifications, NotificationsBeforeNoOp);
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Cosmetic refresh keeps the selected key"), Toolkit->GetSelectedItemKeyForTesting() == ItemKey);
	TestTrue(TEXT("Cosmetic refresh updates item Details"), GetSelectedItemDisplayName(Toolkit).EqualTo(Item.DisplayName));
	TestTrue(TEXT("Cosmetic refresh preserves slot filters"), Toolkit->GetItemsViewForTesting()->HasSlotFilterForTesting(SlotName));
	TestTrue(TEXT("Actual Details DisplayName property edit succeeds"), EditSelectedItemDisplayName(Toolkit, FText::FromString(TEXT("Renamed from Details handler"))));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestFalse(TEXT("Details cosmetic route does not request a preview rebuild"), Toolkit->DoesPreviewNeedBuildForTesting());
	TestTrue(TEXT("Details cosmetic route retains preview output"), StagedCollection->GetBuiltData().IsValid());
	TestEqual(TEXT("Details cosmetic route emits no build invalidation"), BuildInvalidations, 0);
	TestTrue(TEXT("Details cosmetic label reaches shared staging"), StagedCollection->TryFindItem(ItemKey, Item) && Item.DisplayName.ToString() == TEXT("Renamed from Details handler"));
	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	if (!TestTrue(TEXT("UI readback requires actual Python"), Python && Python->IsPythonAvailable()))
	{
		return false;
	}
	const auto VerifyPythonUIReadback = [this, Python, Collection](bool bCommitted)
	{
		FPythonCommandEx Command;
		Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		Command.Command = FString::Printf(TEXT(
			"import unreal\n"
			"collection = unreal.load_object(None, '%s')\n"
			"session = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem).open_collection_session(collection, 'PythonTest')\n"
			"assert any(str(item.get_editor_property('display_name')) == 'Renamed from Details handler' for item in session.get_staged_collection().get_items())\n"
			"assert any(str(item.get_editor_property('display_name')) == 'Renamed from Details handler' for item in collection.get_items()) == %s\n"
			), *Collection->GetPathName(), bCommitted ? TEXT("True") : TEXT("False"));
		return TestTrue(TEXT("Actual Python reads the UI handler's shared edit and explicit commit state"), Python->ExecPythonCommandEx(Command));
	};
	if (!VerifyPythonUIReadback(false))
	{
		return false;
	}
	TestEqual(TEXT("Cosmetic presentation refresh does not assemble either quality"),
		AssemblyRequests.GetCount(), 0);
	Session->GetStagedInstance()->SetSingleSlotSelection(SlotName, ItemKey);
	Session->NotifyStagedInstanceModified();
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	const int32 AssemblyRequestsAfterInstanceEdit = AssemblyRequests.GetCount();
	TestTrue(TEXT("An actual Instance edit refreshes assembly"), AssemblyRequestsAfterInstanceEdit > 0);
	const FText NameBeforeUndo = Item.DisplayName;
	Item.DisplayName = FText::FromString(TEXT("Transactional cosmetic label"));
	TestTrue(TEXT("Actual Details cosmetic edit after a dirty Instance edit succeeds"), EditSelectedItemDisplayName(Toolkit, Item.DisplayName));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestEqual(TEXT("Existing Instance dirtiness does not reassemble a cosmetic edit"),
		AssemblyRequests.GetCount(), AssemblyRequestsAfterInstanceEdit);
	TestTrue(TEXT("Cosmetic item edit can be undone"), GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Cosmetic undo restores the item Details label"), GetSelectedItemDisplayName(Toolkit).EqualTo(NameBeforeUndo));
	TestTrue(TEXT("Cosmetic item edit can be redone"), GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Cosmetic redo restores the edited Details label"), GetSelectedItemDisplayName(Toolkit).EqualTo(Item.DisplayName));
	TestEqual(TEXT("Cosmetic undo and redo emit no build invalidation"), BuildInvalidations, 0);
	TestEqual(TEXT("Cosmetic undo and redo do not assemble"),
		AssemblyRequests.GetCount(), AssemblyRequestsAfterInstanceEdit);
	TestTrue(TEXT("Cosmetic undo and redo retain preview output"), StagedCollection->GetBuiltData().IsValid());

	Item.Variation = FName(TEXT("FirstRename"));
	const FMetaHumanPaletteItemKey FirstKey = Item.GetItemKey();
	TestTrue(TEXT("External session can change the selected item's key"), Session->UpdateItem(ItemKey, Item));
	Item.Variation = FName(TEXT("SecondRename"));
	const FMetaHumanPaletteItemKey SecondKey = Item.GetItemKey();
	TestTrue(TEXT("Multiple key changes can coalesce before presentation refresh"), Session->UpdateItem(FirstKey, Item));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Selected tile follows the complete key-change chain"), Toolkit->GetSelectedItemKeyForTesting() == SecondKey);
	TestTrue(TEXT("Key-changing edits still request a preview build"), Toolkit->DoesPreviewNeedBuildForTesting());
	TestTrue(TEXT("Key-changing edits invalidate staging but retain committed Production"), !StagedCollection->GetBuiltData().IsValid() && Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("Key changes preserve active slot filters"), Toolkit->GetItemsViewForTesting()->HasSlotFilterForTesting(SlotName));
	TestEqual(TEXT("Each key-changing edit invalidates preview"), BuildInvalidations, 2);
	Toolkit->GetItemsViewForTesting()->SelectItemForTesting(OtherItemKey);
	Item.Variation = FName(TEXT("UnselectedRename"));
	TestTrue(TEXT("An unselected item can change key"), Session->UpdateItem(SecondKey, Item));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Unselected key changes do not steal selection"), Toolkit->GetSelectedItemKeyForTesting() == OtherItemKey);
	FMetaHumanCharacterPaletteItem ConflictingItem;
	TestTrue(TEXT("Fixture exposes the other item"), StagedCollection->TryFindItem(OtherItemKey, ConflictingItem));
	const int32 NotificationsBeforeConflict = AuthoringNotifications;
	TestFalse(TEXT("A conflicting key update is rejected"), Session->UpdateItem(Item.GetItemKey(), ConflictingItem));
	TestEqual(TEXT("Rejected key conflict emits no dirty notification"), AuthoringNotifications, NotificationsBeforeConflict);
	TestTrue(TEXT("Rejected key conflict leaves the original staged item"), StagedCollection->ContainsItem(Item.GetItemKey()));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Rejected key changes do not disturb the selected tile"), Toolkit->GetSelectedItemKeyForTesting() == OtherItemKey);
	const FMetaHumanPaletteItemKey CurrentKey = Item.GetItemKey();
	TestTrue(TEXT("Reselect the item before a pending key remap"), Toolkit->GetItemsViewForTesting()->SelectItemForTesting(CurrentKey));
	Item.Variation = FName(TEXT("PendingManualSelection"));
	TestTrue(TEXT("Create a selected-key remap without refreshing"), Session->UpdateItem(CurrentKey, Item));
	TestTrue(TEXT("Manual selection can change before the queued refresh"), Toolkit->GetItemsViewForTesting()->SelectItemForTesting(OtherItemKey));
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Manual selection wins over a pending key remap"), Toolkit->GetSelectedItemKeyForTesting() == OtherItemKey);
	const FMetaHumanPaletteItemKey UndoStartKey = Item.GetItemKey();
	TestTrue(TEXT("Select the item for key-change transaction checks"), Toolkit->GetItemsViewForTesting()->SelectItemForTesting(UndoStartKey));
	Item.Variation = TEXT("UndoVariationA");
	const FMetaHumanPaletteItemKey UndoFirstKey = Item.GetItemKey();
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "VariationUndoA", "Rename item variation"));
		TestTrue(TEXT("Transactional key rename succeeds"), Session->UpdateItem(UndoStartKey, Item));
	}
	TestTrue(TEXT("Key change undoes before queued refresh"), GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Undo before refresh restores the selected original key"), Toolkit->GetSelectedItemKeyForTesting() == UndoStartKey);
	TestTrue(TEXT("Key change can redo"), GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Redo restores renamed tile selection"), Toolkit->GetSelectedItemKeyForTesting() == UndoFirstKey);
	Item.Variation = TEXT("UndoVariationB");
	const FMetaHumanPaletteItemKey UndoSecondKey = Item.GetItemKey();
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "VariationUndoB", "Rename item variation again"));
		TestTrue(TEXT("Second transactional key rename succeeds"), Session->UpdateItem(UndoFirstKey, Item));
	}
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Refreshed tile follows second rename"), Toolkit->GetSelectedItemKeyForTesting() == UndoSecondKey);
	TestTrue(TEXT("Key change undoes after refresh"), GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Undo after refresh preserves prior renamed key"), Toolkit->GetSelectedItemKeyForTesting() == UndoFirstKey);
	TestTrue(TEXT("Second key rename redoes"), GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Second redo selects the second renamed key"), Toolkit->GetSelectedItemKeyForTesting() == UndoSecondKey);
	TestTrue(TEXT("Undo key remaps preserve the active filter"), Toolkit->GetItemsViewForTesting()->HasSlotFilterForTesting(SlotName));
	TestTrue(TEXT("First queued undo succeeds"), GEditor->UndoTransaction());
	TestTrue(TEXT("Second queued undo succeeds"), GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Queued undo key mappings coalesce to the original tile"), Toolkit->GetSelectedItemKeyForTesting() == UndoStartKey);
	TestTrue(TEXT("First queued redo succeeds"), GEditor->RedoTransaction());
	TestTrue(TEXT("Second queued redo succeeds"), GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Queued redo key mappings coalesce to the final tile"), Toolkit->GetSelectedItemKeyForTesting() == UndoSecondKey);
	TestTrue(TEXT("Manual selection overrides transaction remaps"), Toolkit->GetItemsViewForTesting()->SelectItemForTesting(OtherItemKey));
	TestTrue(TEXT("Undo while another item is selected"), GEditor->UndoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Undo does not steal manual selection"), Toolkit->GetSelectedItemKeyForTesting() == OtherItemKey);
	TestTrue(TEXT("Redo while another item is selected"), GEditor->RedoTransaction());
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Redo does not steal manual selection"), Toolkit->GetSelectedItemKeyForTesting() == OtherItemKey);
	Specs.RuntimeSpec->Slots.FindChecked(SlotName).bVisibleToUser = false;
	Session->NotifyStagedCollectionModified();
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestFalse(TEXT("Refresh prunes a filter for a slot that is no longer visible"), Toolkit->GetItemsViewForTesting()->HasSlotFilterForTesting(SlotName));
	Specs.RuntimeSpec->Slots.FindChecked(SlotName).bVisibleToUser = true;
	Session->NotifyStagedCollectionModified();
	Toolkit->RefreshSharedCollectionPresentationForTesting();
	TestTrue(TEXT("Select a visible item for UI commit readback"), Toolkit->GetItemsViewForTesting()->SelectItemForTesting(OtherItemKey));
	TestTrue(TEXT("Actual Details DisplayName property edit succeeds"), EditSelectedItemDisplayName(Toolkit, FText::FromString(TEXT("Renamed from Details handler"))));
	CastChecked<UMetaHumanCharacterTestPipeline>(Session->GetStagedPipeline())->SetPersistentSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Session->GetStagedPipeline()->GetMutableEditorPipeline())->SetPersistentSpecification(Specs.EditorSpec);
	const TSharedPtr<FUICommandInfo> ApplyCommand = FMetaHumanCharacterPaletteEditorCommands::Get().Apply;
	TestTrue(TEXT("The actual toolbar Apply commits the UI handler edit"), Toolkit->GetToolkitCommands()->ExecuteAction(ApplyCommand.ToSharedRef()));
	return VerifyPythonUIReadback(true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanInstanceSharedReplacementTest,
	"MetaHuman.Creator.Collection.SharedReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanInstanceSharedReplacementTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanReplacement_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* CollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	ON_SCOPE_EXIT
	{
		EditingSubsystem->ReleaseInstanceSession(Instance, true);
		EditingSubsystem->ReleaseCollectionSession(Collection, true);
	};
	CollectionSession->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(CollectionSession->GetStagedPipeline());
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("ReplacementSlot"));
	Specs.AddSlot(SlotName);
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UStaticMesh::StaticClass());
	Pipeline->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);
	UStaticMesh* SourceAsset = NewObject<UStaticMesh>();
	UStaticMesh* TargetAsset = NewObject<UStaticMesh>();
	const FMetaHumanPaletteItemKey SourceKey = CollectionSession->AddPrincipalAsset(SlotName, FSoftObjectPath(SourceAsset));
	const FMetaHumanPaletteItemKey TargetKey = CollectionSession->AddPrincipalAsset(SlotName, FSoftObjectPath(TargetAsset));
	if (!TestFalse(TEXT("Replacement source key exists"), SourceKey.IsNull())
		|| !TestFalse(TEXT("Replacement target key exists"), TargetKey.IsNull())
		|| !TestTrue(TEXT("Replacement fixture builds for Production"), CollectionSession->ApplyChanges()))
	{
		return false;
	}
	Instance->SetMetaHumanCollection(Collection);
	const FMetaHumanPipelineSlotSelection SourceSelection(SlotName, SourceKey);
	const FMetaHumanPipelineSlotSelection TargetSelection(SlotName, TargetKey);
	TestTrue(TEXT("Committed Instance starts with the source selection"), Instance->TryAddSlotSelection(SourceSelection));
	TestNull(TEXT("Looking up an Instance session does not create one"), EditingSubsystem->FindInstanceSession(Instance));
	UMetaHumanInstanceSessionHandle* Session = OpenTestInstanceSession(EditingSubsystem, Instance);
	UMetaHumanInstanceEditingSession* RetainedSession = Session->GetSession();
	TestTrue(TEXT("Replacement finds a retained headless session"), EditingSubsystem->FindInstanceSession(Instance) == RetainedSession);
	UMetaHumanInstance* StagedInstance = Session->GetStagedInstance();
	const FProperty* CookProperty = FindFProperty<FProperty>(UMetaHumanInstance::StaticClass(), TEXT("ShouldCookAsAssembled"));
	if (!TestNotNull(TEXT("Replacement fixture exposes an unrelated authoring setting"), CookProperty))
	{
		return false;
	}
	*CookProperty->ContainerPtrToValuePtr<uint8>(StagedInstance) = static_cast<uint8>(EMetaHumanInstanceCookBehavior::No);
	Session->NotifyStagedInstanceModified();
	int32 ReplacementNotifications = 0;
	Session->GetSession()->OnSessionChanged.AddLambda([&ReplacementNotifications]() { ++ReplacementNotifications; });
	ON_SCOPE_EXIT
	{
		RetainedSession->OnSessionChanged.Clear();
	};
	TestTrue(TEXT("Dialog replacement writes the retained workspace without applying"),
		UE::MetaHuman::StageInstanceSlotSelectionReplacement(RetainedSession, { TargetSelection }) == UE::MetaHuman::EInstanceReplacementResult::Staged);
	TestTrue(TEXT("Replacement notifies an open editor"), ReplacementNotifications > 0 && Session->HasUnappliedEdits());
	TestTrue(TEXT("Replacement remains staged until Apply"), StagedInstance->ContainsSlotSelection(TargetSelection) && Instance->ContainsSlotSelection(SourceSelection));
	TestEqual(TEXT("Replacement preserves unrelated staged settings"), *CookProperty->ContainerPtrToValuePtr<uint8>(StagedInstance), static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	TestTrue(TEXT("Staged replacement can be undone"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo restores the staged source selection"), StagedInstance->ContainsSlotSelection(SourceSelection));
	TestTrue(TEXT("Staged replacement can be redone"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redo restores the staged replacement"), StagedInstance->ContainsSlotSelection(TargetSelection));
	const FMetaHumanPipelineSlotSelection CrossSlotSelection(FName(TEXT("WrongSlot")), SourceKey);
	TestFalse(TEXT("Structurally invalid cross-slot replacement is rejected"), Session->ReplaceSlotSelections({ CrossSlotSelection }));
	TestTrue(TEXT("Rejected replacement does not clear existing staging"), StagedInstance->ContainsSlotSelection(TargetSelection));
	TestTrue(TEXT("Replacement does not invalidate committed Collection Production data"), Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("Applying the retained session commits the replacement"), Session->ApplyChanges());
	TestTrue(TEXT("Later Apply cannot overwrite the replacement with stale selections"), Instance->ContainsSlotSelection(TargetSelection) && !Instance->ContainsSlotSelection(SourceSelection));
	TestEqual(TEXT("Apply also retains the unrelated authoring setting"), *CookProperty->ContainerPtrToValuePtr<uint8>(Instance), static_cast<uint8>(EMetaHumanInstanceCookBehavior::No));
	const int32 PreviousNotifications = ReplacementNotifications;
	TestTrue(TEXT("Replacing a selection with itself is a no-op"), Session->ReplaceSlotSelections({ TargetSelection }));
	TestTrue(TEXT("No-op replacement stays clean and emits no refresh"), !Session->HasUnappliedEdits() && ReplacementNotifications == PreviousNotifications);
	EditingSubsystem->ReleaseInstanceSession(Instance, true);
	TestTrue(TEXT("A dialog using a stale session refuses replacement"),
		UE::MetaHuman::StageInstanceSlotSelectionReplacement(RetainedSession, { SourceSelection }) == UE::MetaHuman::EInstanceReplacementResult::Failed);
	TestTrue(TEXT("Stale-session rejection leaves committed selections intact"), Instance->ContainsSlotSelection(TargetSelection));
	TestTrue(TEXT("A dialog without a session commits through its temporary workspace"),
		UE::MetaHuman::ApplyInstanceSlotSelectionReplacement(Instance, { SourceSelection }) == UE::MetaHuman::EInstanceReplacementResult::Applied);
	TestTrue(TEXT("Temporary-session replacement updates the committed asset"), Instance->ContainsSlotSelection(SourceSelection) && !Instance->ContainsSlotSelection(TargetSelection));
	TestNull(TEXT("Temporary replacement session is removed after commit"), EditingSubsystem->FindInstanceSession(Instance));
	UMetaHumanInstanceSessionHandle* CleanAfterReplacementSession = OpenTestInstanceSession(EditingSubsystem, Instance);
	TestTrue(TEXT("Committed replacement can be undone with a new session open"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo resynchronizes a clean session with committed selections"),
		Instance->ContainsSlotSelection(TargetSelection) && CleanAfterReplacementSession->GetStagedInstance()->ContainsSlotSelection(TargetSelection));
	TestFalse(TEXT("Committed undo leaves a clean session clean"), CleanAfterReplacementSession->HasUnappliedEdits());
	TestTrue(TEXT("Committed replacement can be redone with a new session open"), GEditor->RedoTransaction());
	TestTrue(TEXT("Redo resynchronizes a clean session"),
		Instance->ContainsSlotSelection(SourceSelection) && CleanAfterReplacementSession->GetStagedInstance()->ContainsSlotSelection(SourceSelection));
	*CookProperty->ContainerPtrToValuePtr<uint8>(CleanAfterReplacementSession->GetStagedInstance()) = static_cast<uint8>(EMetaHumanInstanceCookBehavior::Yes);
	CleanAfterReplacementSession->NotifyStagedInstanceModified();
	TestTrue(TEXT("Committed replacement undo preserves a dirty workspace"), GEditor->UndoTransaction());
	TestEqual(TEXT("Dirty staging is not discarded by committed undo"),
		*CookProperty->ContainerPtrToValuePtr<uint8>(CleanAfterReplacementSession->GetStagedInstance()), static_cast<uint8>(EMetaHumanInstanceCookBehavior::Yes));
	TestFalse(TEXT("Dirty session cannot overwrite a conflicting committed undo"), CleanAfterReplacementSession->ApplyChanges());
	TestTrue(TEXT("Rejected conflicting Apply leaves the committed undo intact"), Instance->ContainsSlotSelection(TargetSelection));
	EditingSubsystem->ReleaseInstanceSession(Instance, true);
	TestTrue(TEXT("Invalid temporary-session replacement is rejected"),
		UE::MetaHuman::ApplyInstanceSlotSelectionReplacement(Instance, { CrossSlotSelection }) == UE::MetaHuman::EInstanceReplacementResult::Failed);
	TestTrue(TEXT("Rejected temporary replacement keeps committed selections intact"), Instance->ContainsSlotSelection(TargetSelection));
	TestNull(TEXT("Rejected temporary-session replacement leaves no registry entry"), EditingSubsystem->FindInstanceSession(Instance));
	Package->SetDirtyFlag(false);
	TestTrue(TEXT("No-session replacement with identical selections is unchanged"),
		UE::MetaHuman::ApplyInstanceSlotSelectionReplacement(Instance, { TargetSelection }) == UE::MetaHuman::EInstanceReplacementResult::Unchanged);
	TestFalse(TEXT("Unchanged temporary replacement does not dirty the committed package"), Package->IsDirty());
	TestNull(TEXT("Unchanged replacement leaves no registry entry"), EditingSubsystem->FindInstanceSession(Instance));
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionPersistentEditingSessionTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.PersistentEditingSession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionPersistentEditingSessionTest::RunTest(const FString& InParams)
{
	const FString TestFolder = FString::Printf(TEXT("/Game/MetaHumanEditingSessionTests/Run_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString CollectionPackageName = TestFolder + TEXT("/Collection");
	const FString InstancePackageName = TestFolder + TEXT("/StandaloneInstance");
	const FString CollectionFilename = FPackageName::LongPackageNameToFilename(CollectionPackageName, FPackageName::GetAssetPackageExtension());
	const FString InstanceFilename = FPackageName::LongPackageNameToFilename(InstancePackageName, FPackageName::GetAssetPackageExtension());
	const FString TestDirectory = FPaths::GetPath(CollectionFilename);
	if (!TestTrue(TEXT("Temporary package directory is available"), IFileManager::Get().MakeDirectory(*TestDirectory, true)))
	{
		return false;
	}
	UPackage* CollectionPackage = CreatePackage(*CollectionPackageName);
	UPackage* InstancePackage = CreatePackage(*InstancePackageName);
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(CollectionPackage, TEXT("Collection"), RF_Public | RF_Standalone);
	UMetaHumanInstance* StandaloneInstance = NewObject<UMetaHumanInstance>(InstancePackage, TEXT("StandaloneInstance"), RF_Public | RF_Standalone);
	UMetaHumanCollectionEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();

	// Reload both packages together so the standalone Instance reference is remapped.
	ON_SCOPE_EXIT
	{
		UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);
		if (IsValid(StandaloneInstance))
		{
			EditingSubsystem->ReleaseInstanceSession(StandaloneInstance, true);
		}
		if (IsValid(Collection))
		{
			EditingSubsystem->ReleaseCollectionSession(Collection, true);
		}
		TArray<UPackage*> PackagesToUnload;
		if (UPackage* LoadedInstancePackage = FindPackage(nullptr, *InstancePackageName))
		{
			PackagesToUnload.Add(LoadedInstancePackage);
		}
		if (UPackage* LoadedCollectionPackage = FindPackage(nullptr, *CollectionPackageName))
		{
			PackagesToUnload.Add(LoadedCollectionPackage);
		}
		UPackageTools::FUnloadPackageParams UnloadParams(PackagesToUnload);
		UnloadParams.bUnloadDirtyPackages = true;
		UPackageTools::UnloadPackages(UnloadParams);
		if (!UnloadParams.OutErrorMessage.IsEmpty())
		{
			AddWarning(UnloadParams.OutErrorMessage.ToString());
		}
		if (!IFileManager::Get().DeleteDirectory(*TestDirectory, false, true))
		{
			AddWarning(TEXT("Temporary persistence-test files could not be deleted."));
		}
	};

	const auto SaveAssetPackage = [this](UPackage* Package, UObject* Asset, const FString& Filename) -> bool
	{
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Standalone;
		SaveArgs.bSlowTask = false;
		if (!TestTrue(TEXT("SavePackage writes the real asset to disk"), UPackage::SavePackage(Package, Asset, *Filename, SaveArgs)))
		{
			return false;
		}
		Package->SetDirtyFlag(false);
		return true;
	};

	const auto ReloadAssets = [this, EditingSubsystem, &CollectionPackage, &InstancePackage, &Collection, &StandaloneInstance,
		CollectionPackageName, InstancePackageName]() -> bool
	{
		EditingSubsystem->ReleaseInstanceSession(StandaloneInstance, true);
		EditingSubsystem->ReleaseCollectionSession(Collection, true);

		FText ReloadError;
		const TArray<UPackage*> PackagesToReload = { CollectionPackage, InstancePackage };
		// Force disk reload even when the test deliberately dirties the in-memory asset.
		const bool bReloaded = UPackageTools::ReloadPackages(PackagesToReload, ReloadError, EReloadPackagesInteractionMode::AssumePositive);
		CollectionPackage = FindPackage(nullptr, *CollectionPackageName);
		InstancePackage = FindPackage(nullptr, *InstancePackageName);
		Collection = nullptr;
		StandaloneInstance = nullptr;
		if (!TestTrue(TEXT("ReloadPackages replaces saved packages from disk without prompting"), bReloaded))
		{
			AddError(ReloadError.ToString());
			return false;
		}
		Collection = LoadObject<UMetaHumanCollection>(nullptr, *(CollectionPackageName + TEXT(".Collection")));
		StandaloneInstance = LoadObject<UMetaHumanInstance>(nullptr, *(InstancePackageName + TEXT(".StandaloneInstance")));
		const bool bCollectionLoaded = TestNotNull(TEXT("Collection loads from its saved package"), Collection);
		const bool bInstanceLoaded = TestNotNull(TEXT("Standalone Instance loads from its saved package"), StandaloneInstance);
		return bCollectionLoaded && bInstanceLoaded;
	};

	UMetaHumanCollectionSessionHandle* CollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	if (!TestNotNull(TEXT("Persistent Collection opens a shared session"), CollectionSession))
	{
		return false;
	}
	UMetaHumanCollection* StagedCollection = CollectionSession->GetStagedCollection();
	TestFalse(TEXT("The staged Collection does not propagate RF_Transient to inline subobjects"), StagedCollection->HasAnyFlags(RF_Transient));
	// Match EditInlineNew's propagated flags when constructing a Pipeline in Details.
	UMetaHumanCharacterTestPipeline* StagedPipeline = NewObject<UMetaHumanCharacterTestPipeline>(
		StagedCollection, UMetaHumanCharacterTestPipeline::StaticClass(), NAME_None,
		StagedCollection->GetMaskedFlags(RF_PropagateToSubObjects));
	StagedCollection->SetPipeline(StagedPipeline);
	CollectionSession->NotifyStagedCollectionModified();
	TestFalse(TEXT("EditInlineNew does not make the Pipeline transient"), StagedPipeline->HasAnyFlags(RF_Transient));
	UMetaHumanCollectionEditorPipeline* StagedEditorPipeline = StagedPipeline->GetMutableEditorPipeline();
	if (!TestNotNull(TEXT("The inline Pipeline owns an editor Pipeline"), StagedEditorPipeline))
	{
		return false;
	}
	TestFalse(TEXT("EditInlineNew does not make the nested editor Pipeline transient"), StagedEditorPipeline->HasAnyFlags(RF_Transient));
	StagedPipeline->TransientScratchSpecification = NewObject<UMetaHumanCharacterPipelineSpecification>(StagedPipeline, NAME_None, RF_Transient);
	TestTrue(TEXT("A Pipeline may intentionally own a transient scratch subobject"),
		StagedPipeline->TransientScratchSpecification->HasAnyFlags(RF_Transient));
	StagedPipeline->EditingSafetyValues = { 11, 23 };
	FInstancedPropertyBag DefaultOverrides;
	const FName DefaultParameterName(TEXT("DefaultSessionValue"));
	DefaultOverrides.AddProperty(DefaultParameterName, EPropertyBagPropertyType::Float);
	if (!TestTrue(TEXT("Default Instance test parameter accepts a float"),
		DefaultOverrides.SetValueFloat(DefaultParameterName, 1.25f) == EPropertyBagResult::Success))
	{
		return false;
	}
	CollectionSession->GetStagedInstance()->OverrideInstanceParameters(FMetaHumanPaletteItemPath(), DefaultOverrides);
	CollectionSession->NotifyStagedInstanceModified();
	CollectionSession->NotifyStagedCollectionModified();
	if (!TestTrue(TEXT("Initial Production Apply succeeds"), CollectionSession->ApplyChanges()))
	{
		return false;
	}
	TestTrue(TEXT("Initial committed output is built for Production"),
		Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production && Collection->GetBuiltData().IsValid());
	const UMetaHumanCollectionPipeline* CommittedPipeline = Collection->GetPipeline();
	TestTrue(TEXT("Applying an inline Pipeline preserves its non-transient flag"),
		CommittedPipeline && CommittedPipeline->GetOuter() == Collection && !CommittedPipeline->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Applying preserves the nested editor Pipeline non-transient flag"),
		CommittedPipeline && CommittedPipeline->GetEditorPipeline()
		&& CommittedPipeline->GetEditorPipeline()->GetOuter() == CommittedPipeline
		&& !CommittedPipeline->GetEditorPipeline()->HasAnyFlags(RF_Transient));
	const UMetaHumanCharacterTestPipeline* CommittedTestPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(CommittedPipeline);
	TestTrue(TEXT("Applying preserves deliberately transient nested Pipeline objects"),
		CommittedTestPipeline->TransientScratchSpecification
		&& CommittedTestPipeline->TransientScratchSpecification->GetOuter() == CommittedTestPipeline
		&& CommittedTestPipeline->TransientScratchSpecification->HasAnyFlags(RF_Transient));
	const FProperty* UnpackSettingProperty = FindFProperty<FProperty>(UMetaHumanCollection::StaticClass(), GET_MEMBER_NAME_CHECKED(UMetaHumanCollection, UnpackFolderPath));
	if (!TestNotNull(TEXT("Persistent unpack setting is reflected"), UnpackSettingProperty))
	{
		return false;
	}
	CollectionSession->GetStagedCollection()->UnpackFolderPath = TEXT("SavedWithoutRebuild");
	FPropertyChangedEvent UnpackSettingEvent(const_cast<FProperty*>(UnpackSettingProperty));
	CollectionSession->GetStagedCollection()->PostEditChangeProperty(UnpackSettingEvent);
	TestEqual(TEXT("Direct unpack setting commits before SavePackage"), Collection->UnpackFolderPath, FString(TEXT("SavedWithoutRebuild")));
	TestTrue(TEXT("Direct unpack setting keeps Production output valid before saving"), Collection->GetBuiltData().IsValid());
	if (!SaveAssetPackage(CollectionPackage, Collection, CollectionFilename))
	{
		return false;
	}

	UMetaHumanInstanceSessionHandle* InstanceSession = OpenTestInstanceSession(EditingSubsystem, StandaloneInstance);
	if (!TestNotNull(TEXT("Standalone Instance opens a shared session"), InstanceSession))
	{
		return false;
	}
	InstanceSession->GetStagedInstance()->SetMetaHumanCollection(Collection);
	FInstancedPropertyBag StandaloneOverrides;
	const FName StandaloneParameterName(TEXT("StandaloneSessionValue"));
	StandaloneOverrides.AddProperty(StandaloneParameterName, EPropertyBagPropertyType::Float);
	if (!TestTrue(TEXT("Standalone Instance test parameter accepts a float"),
		StandaloneOverrides.SetValueFloat(StandaloneParameterName, 2.5f) == EPropertyBagResult::Success))
	{
		return false;
	}
	InstanceSession->GetStagedInstance()->OverrideInstanceParameters(FMetaHumanPaletteItemPath(), StandaloneOverrides);
	InstanceSession->NotifyStagedInstanceModified();
	if (!TestTrue(TEXT("Standalone Instance Apply commits its Collection reference"), InstanceSession->ApplyChanges())
		|| !SaveAssetPackage(InstancePackage, StandaloneInstance, InstanceFilename))
	{
		return false;
	}
	// Prove that reload reads disk rather than reusing the already-loaded UObject graph.
	CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues = { 999 };
	if (!ReloadAssets())
	{
		return false;
	}

	const UMetaHumanCharacterTestPipeline* ReloadedPipeline = Cast<UMetaHumanCharacterTestPipeline>(Collection->GetPipeline());
	if (!TestNotNull(TEXT("Owned pipeline survives disk reload"), ReloadedPipeline))
	{
		return false;
	}
	TestTrue(TEXT("Pipeline array settings survive disk reload"), ReloadedPipeline->EditingSafetyValues == TArray<int32>({ 11, 23 }));
	TestTrue(TEXT("Production built output survives disk reload"),
		Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production && Collection->GetBuiltData().IsValid());
	TestEqual(TEXT("Direct unpack preference survives disk reload without Apply"), Collection->UnpackFolderPath, FString(TEXT("SavedWithoutRebuild")));
	const FMetaHumanPipelineBuiltData* RootBuiltData = Collection->GetBuiltData().PaletteBuiltData.ItemBuiltData.View().Find(FMetaHumanPaletteItemPath());
	TestTrue(TEXT("Serialized root output retains the pipeline build-output struct"),
		RootBuiltData && RootBuiltData->BuildOutput.GetScriptStruct() == FMetaHumanCharacterTestBuildOutput::StaticStruct());
	TestTrue(TEXT("Reloaded pipeline is owned by the reloaded Collection"), ReloadedPipeline->GetOuter() == Collection);
	TestTrue(TEXT("Reloaded inline Pipeline has no transient flag"), !ReloadedPipeline->HasAnyFlags(RF_Transient));
	TestNull(TEXT("Deliberately transient Pipeline scratch object is not serialized"), ReloadedPipeline->TransientScratchSpecification.Get());
	TestTrue(TEXT("Reloaded inline Pipeline retains its nested editor Pipeline"),
		ReloadedPipeline->GetEditorPipeline()
		&& ReloadedPipeline->GetEditorPipeline()->GetOuter() == ReloadedPipeline
		&& !ReloadedPipeline->GetEditorPipeline()->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Reloaded default Instance still belongs to the Collection"),
		Collection->GetDefaultInstance()->GetMetaHumanCollection() == Collection);
	TestTrue(TEXT("Reloaded standalone Instance references the reloaded Collection"),
		StandaloneInstance->GetMetaHumanCollection() == Collection);
	const FInstancedPropertyBag DefaultSavedOverrides = Collection->GetDefaultInstance()->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath());
	const auto DefaultSavedValue = DefaultSavedOverrides.GetValueFloat(DefaultParameterName);
	TestTrue(TEXT("Default Instance parameter survives disk reload"), DefaultSavedValue.IsValid() && DefaultSavedValue.GetValue() == 1.25f);
	const FInstancedPropertyBag StandaloneSavedOverrides = StandaloneInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath());
	const auto StandaloneSavedValue = StandaloneSavedOverrides.GetValueFloat(StandaloneParameterName);
	TestTrue(TEXT("Standalone Instance parameter survives disk reload"), StandaloneSavedValue.IsValid() && StandaloneSavedValue.GetValue() == 2.5f);

	CollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	if (!TestNotNull(TEXT("Reloaded Collection opens a fresh editing session"), CollectionSession))
	{
		return false;
	}
	StagedPipeline = Cast<UMetaHumanCharacterTestPipeline>(CollectionSession->GetStagedPipeline());
	if (!TestNotNull(TEXT("Reloaded pipeline can be staged for correction"), StagedPipeline))
	{
		return false;
	}
	StagedPipeline->EditingSafetyValues = { 31 };
	CollectionSession->NotifyStagedCollectionModified();
	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(true);
	const bool bFailedApplySucceeded = CollectionSession->ApplyChanges();
	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);
	TestFalse(TEXT("Production build failure rejects Apply"), bFailedApplySucceeded);
	TestTrue(TEXT("Failed Apply commits settings but leaves Production built output absent"),
		Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production && !Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("Failed Apply leaves the session dirty for retry"), CollectionSession->HasCollectionEdits());
	if (!SaveAssetPackage(CollectionPackage, Collection, CollectionFilename) || !ReloadAssets())
	{
		return false;
	}
	ReloadedPipeline = Cast<UMetaHumanCharacterTestPipeline>(Collection->GetPipeline());
	if (!TestNotNull(TEXT("Failed-build pipeline survives disk reload"), ReloadedPipeline))
	{
		return false;
	}
	TestTrue(TEXT("Failed Apply settings persist as unbuilt"), ReloadedPipeline->EditingSafetyValues == TArray<int32>({ 31 }));
	TestTrue(TEXT("Failed Apply saved to disk remains explicitly unbuilt"),
		Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production && !Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("Standalone Instance remains linked after failed Collection rebuild"),
		StandaloneInstance->GetMetaHumanCollection() == Collection);

	CollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	if (!TestNotNull(TEXT("Unbuilt Collection can open a new correction session"), CollectionSession))
	{
		return false;
	}
	StagedPipeline = Cast<UMetaHumanCharacterTestPipeline>(CollectionSession->GetStagedPipeline());
	if (!TestNotNull(TEXT("Correction session retains saved pipeline settings"), StagedPipeline))
	{
		return false;
	}
	StagedPipeline->EditingSafetyValues = { 47 };
	CollectionSession->NotifyStagedCollectionModified();
	if (!TestTrue(TEXT("Corrected Production Apply rebuilds the Collection"), CollectionSession->ApplyChanges())
		|| !SaveAssetPackage(CollectionPackage, Collection, CollectionFilename)
		|| !ReloadAssets())
	{
		return false;
	}
	ReloadedPipeline = Cast<UMetaHumanCharacterTestPipeline>(Collection->GetPipeline());
	if (!TestNotNull(TEXT("Corrected pipeline loads from disk"), ReloadedPipeline))
	{
		return false;
	}
	TestTrue(TEXT("Corrected pipeline settings survive final reload"), ReloadedPipeline->EditingSafetyValues == TArray<int32>({ 47 }));
	TestTrue(TEXT("Corrected Production output survives final reload"),
		Collection->GetQuality() == EMetaHumanCharacterPaletteBuildQuality::Production && Collection->GetBuiltData().IsValid());
	TestTrue(TEXT("Standalone Instance keeps the Collection reference after retry"),
		StandaloneInstance->GetMetaHumanCollection() == Collection);

	// Build cleanup must never touch authoring objects, so committed pointer Undo restores them intact.
	Collection->SetFlags(RF_Transactional);
	UMetaHumanCharacterTestPipeline* BeforeUndoPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	BeforeUndoPipeline->SetFlags(RF_Public | RF_Standalone);
	BeforeUndoPipeline->TransientScratchSpecification = NewObject<UMetaHumanCharacterPipelineSpecification>(BeforeUndoPipeline, TEXT("UndoIntentionalScratch"), RF_Transient);
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "PersistentSourceUndo", "Replace saved Collection Pipeline"));
		Collection->Modify();
		Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
		CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues = { 83 };
		Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete());
	}
	TestFalse(TEXT("Source build cleanup leaves the replaced Pipeline alone"), BeforeUndoPipeline->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Saved source pointer undo executes with no session"), GEditor->UndoTransaction());
	TestTrue(TEXT("Saved source undo restores original Pipeline identity"), Collection->GetMutablePipeline() == BeforeUndoPipeline);
	TestFalse(TEXT("Saved source undo restores a non-transient Pipeline"), BeforeUndoPipeline->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Saved source undo keeps public/standalone flags"), BeforeUndoPipeline->HasAllFlags(RF_Public | RF_Standalone));
	TestTrue(TEXT("Saved source undo preserves intentional transient child"), BeforeUndoPipeline->TransientScratchSpecification->HasAnyFlags(RF_Transient));
	if (!SaveAssetPackage(CollectionPackage, Collection, CollectionFilename) || !ReloadAssets())
	{
		return false;
	}
	ReloadedPipeline = Cast<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	if (!TestNotNull(TEXT("Undo-restored source Pipeline survives real disk reload"), ReloadedPipeline))
	{
		return false;
	}
	TestTrue(TEXT("Undo-restored source settings survive real disk reload"), ReloadedPipeline->EditingSafetyValues == TArray<int32>({ 47 }));
	TestFalse(TEXT("Authoring undo saves explicitly unbuilt output"), Collection->IsBuilt());
	TestNull(TEXT("Intentional transient child is still omitted on save"), ReloadedPipeline->TransientScratchSpecification.Get());

	CollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	UMetaHumanCollection* UndoStagedCollection = CollectionSession->GetStagedCollection();
	UMetaHumanCharacterTestPipeline* UndoStagedPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(CollectionSession->GetStagedPipeline());
	UndoStagedPipeline->TransientScratchSpecification = NewObject<UMetaHumanCharacterPipelineSpecification>(UndoStagedPipeline, TEXT("StagedUndoScratch"), RF_Transient);
	UndoStagedCollection->SetFlags(RF_Transactional);
	// Creation outside the transaction isolates pointer restoration from object creation undo.
	UMetaHumanCharacterTestPipeline* PreviewReplacement = NewObject<UMetaHumanCharacterTestPipeline>(UndoStagedCollection);
	PreviewReplacement->SetDefaultEditorPipeline();
	PreviewReplacement->EditingSafetyValues = { 97 };
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "PersistentStagedPointerUndo", "Replace staged Collection Pipeline"));
		UndoStagedCollection->Modify();
		UndoStagedCollection->SetPipeline(PreviewReplacement);
		CollectionSession->NotifyStagedCollectionModified();
		UndoStagedCollection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete());
	}
	TestFalse(TEXT("Preview build cleanup leaves the replaced staged Pipeline alone"), UndoStagedPipeline->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Staged pointer undo reattaches a preview-retired Pipeline"), GEditor->UndoTransaction());
	TestTrue(TEXT("Restored staged pointer remains active"), CollectionSession->GetStagedPipeline() == UndoStagedPipeline && !CollectionSession->HasUndoConflict());
	TestFalse(TEXT("Active staged pointer undo restores a non-transient Pipeline"), UndoStagedPipeline->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("Active staged pointer undo preserves intentional transient child"), UndoStagedPipeline->TransientScratchSpecification->HasAnyFlags(RF_Transient));
	if (!TestTrue(TEXT("Undo-restored staging safely applies"), CollectionSession->ApplyChanges())
		|| !SaveAssetPackage(CollectionPackage, Collection, CollectionFilename) || !ReloadAssets())
	{
		return false;
	}
	ReloadedPipeline = Cast<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	if (!TestNotNull(TEXT("Preview-retired then undo-restored Pipeline survives Apply/save/reload"), ReloadedPipeline))
	{
		return false;
	}
	TestTrue(TEXT("Staged pointer undo settings survive Apply/save/reload"), ReloadedPipeline->EditingSafetyValues == TArray<int32>({ 47 }));
	TestTrue(TEXT("Explicit Apply after staged pointer undo saves valid Production output"), Collection->IsBuilt());
	TestNull(TEXT("Staged undo never serializes intentional transient scratch"), ReloadedPipeline->TransientScratchSpecification.Get());

	CollectionSession = OpenTestCollectionSession(EditingSubsystem, Collection);
	UMetaHumanCharacterTestEditorPipeline::SetShouldDelayUnpack(true);
	ON_SCOPE_EXIT
	{
		UMetaHumanCharacterTestEditorPipeline::SetShouldDelayUnpack(false);
		UMetaHumanCharacterTestEditorPipeline::CompleteDelayedUnpack(EMetaHumanBuildStatus::Failed);
	};
	TestFalse(TEXT("Delayed unpack does not report synchronous success"), EditingSubsystem->UnpackCollection(Collection));
	TestTrue(TEXT("Pending unpack keeps the workspace busy"), CollectionSession->IsBusy());
	UMetaHumanCollectionEditingSession* BusySession = CollectionSession->GetSession();
	EditingSubsystem->ReleaseCollectionSession(Collection, true);
	TestEqual(TEXT("Toolkit close/reopen cannot replace a busy workspace"), OpenTestCollectionSession(EditingSubsystem, Collection)->GetSession(), BusySession);
	TestFalse(TEXT("Apply is rejected during pending unpack"), CollectionSession->ApplyChanges());
	TestFalse(TEXT("Discard is rejected during pending unpack"), CollectionSession->DiscardChanges());
	AddExpectedError(TEXT("Pipeline reported failure"), EAutomationExpectedErrorFlags::Contains, 1);
	UMetaHumanCharacterTestEditorPipeline::CompleteDelayedUnpack(EMetaHumanBuildStatus::Failed);
	UMetaHumanCharacterTestEditorPipeline::SetShouldDelayUnpack(false);
	TestFalse(TEXT("Completed failed unpack releases the busy state"), CollectionSession->IsBusy());
	TestTrue(TEXT("Failed unpack retains valid Production data without rebuilding"), Collection->IsBuilt());

	// The source-only item is removed by Apply, destroying the payload passed by reference.
	FMetaHumanCharacterPaletteItem BorrowedInputItem;
	BorrowedInputItem.SlotName = TEXT("BorrowedInput");
	BorrowedInputItem.PipelineProperties.InitializeAs<FMetaHumanStructTransportTestBuildInput>().BuildValue = 61;
	TestTrue(TEXT("Source item holds the borrowed input"), Collection->TryAddItem(BorrowedInputItem));
	const FInstancedStruct& BorrowedInput = Collection->GetItems().Last().PipelineProperties;
	if (!TestTrue(TEXT("Apply snapshots input before replacing its source item"), CollectionSession->ApplyChangesWithBuildInput(BorrowedInput)))
	{
		return false;
	}
	TestTrue(TEXT("Apply removed the input's source storage"), Collection->GetItems().IsEmpty());
	TestEqual(TEXT("Build receives the original borrowed payload"), UMetaHumanCharacterTestEditorPipeline::GetBuiltInputValue(Collection), 61);

	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	if (!TestTrue(TEXT("Workflow coverage requires actual embedded Python"), Python && Python->IsPythonAvailable()))
	{
		return false;
	}
	IConsoleVariable* Enforcement = IConsoleManager::Get().FindConsoleVariable(TEXT("Editor.Scripting.EnforceEditorPropertyAccess"));
	const int32 PreviousEnforcement = Enforcement->GetInt();
	Enforcement->Set(1, ECVF_SetByCode);
	ON_SCOPE_EXIT
	{
		Enforcement->Set(PreviousEnforcement, ECVF_SetByCode);
	};
	FPythonCommandEx PythonCommand;
	PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	PythonCommand.Command = FString::Printf(TEXT(
		"import unreal\n"
		"collection = unreal.load_object(None, '%s')\n"
		"instance = unreal.load_object(None, '%s')\n"
		"subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem)\n"
		"session = subsystem.open_collection_session(collection, 'PythonTest')\n"
		"assert session.is_open() and not session.has_unapplied_edits()\n"
		"def expect_error(call, fragment):\n"
		"    try:\n"
		"        call()\n"
		"    except Exception as error:\n"
		"        assert fragment.lower() in str(error).lower(), str(error)\n"
		"    else:\n"
		"        raise AssertionError('Expected script error: ' + fragment)\n"
		"expect_error(lambda: subsystem.open_instance_session(collection.get_default_instance(), 'PythonTest'), 'get_staged_instance')\n"
		"expect_error(lambda: subsystem.open_collection_session(collection, ''), 'label')\n"
		"def pack(value):\n"
		"    result = unreal.InstancedStruct()\n"
		"    assert result.import_text(value.static_struct().get_path_name() + value.export_text())\n"
		"    return result\n"
		"def unpack(value, shape):\n"
		"    prefix = shape.static_struct().get_path_name()\n"
		"    text = value.export_text()\n"
		"    assert text.startswith(prefix), text\n"
		"    assert shape.import_text(text[len(prefix):])\n"
		"    return shape\n"
		"values = unreal.MetaHumanStructTransportTestParameters()\n"
		"values.set_editor_properties({'count': 42, 'scale': 1.5, 'enabled': True, 'label': 'Struct transport'})\n"
		"payload = pack(values)\n"
		"assert unpack(payload, unreal.MetaHumanStructTransportTestParameters()).get_editor_property('count') == 42\n"
		"path = unreal.MetaHumanPaletteItemPath()\n"
		"adapter = unreal.MetaHumanInstanceStructAdapter\n"
		"default = session.get_staged_instance()\n"
		"adapter.set_instance_parameter_overrides_from_struct(session, path, payload)\n"
		"assert session.has_instance_edits()\n"
		"actual = unpack(adapter.get_instance_parameter_overrides_as_struct(default, path, payload), unreal.MetaHumanStructTransportTestParameters())\n"
		"assert actual.get_editor_property('count') == 42 and actual.get_editor_property('enabled') and actual.get_editor_property('scale') == 1.5 and actual.get_editor_property('label') == 'Struct transport'\n"
		"expect_error(lambda: adapter.set_instance_parameter_overrides_from_struct(session, path, pack(unreal.MetaHumanStructTransportTestUnsupported())), 'unsupported')\n"
		"expect_error(lambda: adapter.set_instance_parameter_overrides_from_struct(session, path, unreal.InstancedStruct()), 'initialized')\n"
		"expect_error(lambda: adapter.get_instance_parameter_overrides_as_struct(default, path, pack(unreal.MetaHumanStructTransportTestBuildInput())), 'absent')\n"
		"expect_error(lambda: adapter.get_instance_parameter_overrides_as_struct(default, path, pack(unreal.MetaHumanStructTransportTestMismatch())), 'type')\n"
		"assert unpack(adapter.get_instance_parameter_overrides_as_struct(default, path, payload), unreal.MetaHumanStructTransportTestParameters()).get_editor_property('count') == 42\n"
		"expect_error(lambda: subsystem.unpack_collection(collection), 'clean')\n"
		"typed_input = unreal.MetaHumanStructTransportTestBuildInput()\n"
		"typed_input.set_editor_property('build_value', 73)\n"
		"build_input = pack(typed_input)\n"
		"assert session.apply_changes_with_build_input(build_input)\n"
		"assert collection.is_built() and not session.is_open()\n"
		"expect_error(lambda: session.get_staged_instance(), 'applied')\n"
		"assert unreal.MetaHumanCharacterTestEditorPipeline.get_built_input_value(collection) == 73\n"
		"committed_default = collection.get_default_instance()\n"
		"expect_error(lambda: adapter.set_instance_parameter_overrides_from_struct(None, path, payload), 'session')\n"
		"assert unpack(adapter.get_instance_parameter_overrides_as_struct(committed_default, path, payload), unreal.MetaHumanStructTransportTestParameters()).get_editor_property('count') == 42\n"
		"instance_session = subsystem.open_instance_session(instance, 'PythonTest')\n"
		"staged = instance_session.get_staged_instance()\n"
		"adapter.set_instance_parameter_overrides_from_struct(instance_session, path, payload)\n"
		"assert instance_session.has_unapplied_edits() and instance_session.is_open()\n"
		"assert instance_session.apply_changes()\n"
		"assert not instance_session.is_open()\n"
		"assert subsystem.find_instance_session(instance) is None, 'a clean session without handles is released'\n"
		"assert unpack(adapter.get_instance_parameter_overrides_as_struct(instance, path, payload), unreal.MetaHumanStructTransportTestParameters()).get_editor_property('count') == 42\n"
		"instance_session = subsystem.open_instance_session(instance, 'PythonTest')\n"
		"assert subsystem.open_instance_session(instance, 'PythonTest') == instance_session, 'opening is idempotent per label'\n"
		"instance_session.close()\n"
		"assert subsystem.find_instance_session(instance) is None\n"
		"expect_error(lambda: instance_session.get_staged_instance(), 'closed by its client')\n"
		"instance_session = subsystem.open_instance_session(instance, 'PythonTest')\n"
		"instance_session.get_staged_instance().set_editor_property('should_cook_as_assembled', unreal.MetaHumanInstanceCookBehavior.YES)\n"
		"instance_session.close()\n"
		"assert subsystem.find_instance_session(instance).has_unapplied_edits(), 'closing keeps edits for review'\n"
		"instance_session = subsystem.open_instance_session(instance, 'PythonTest')\n"
		"assert instance_session.discard_changes()\n"
		"assert subsystem.find_instance_session(instance) is None\n"
		"assert subsystem.unpack_collection(collection)\n"
		"session = subsystem.open_collection_session(collection, 'PythonTest')\n"
		"assert collection.is_built() and not session.has_unapplied_edits()\n"
		"session.close()\n"
		"assert unreal.EditorAssetLibrary.save_loaded_asset(collection)\n"
		"assert unreal.EditorAssetLibrary.save_loaded_asset(instance)\n"
		"del payload, actual, default, committed_default, staged, session, instance_session, collection, instance\n"
		), *Collection->GetPathName(), *StandaloneInstance->GetPathName());
	if (!TestTrue(TEXT("Embedded Python transports structs, applies input/parameters, unpacks committed assets and closes sessions"), Python->ExecPythonCommandEx(PythonCommand)))
	{
		AddError(PythonCommand.CommandResult);
		return false;
	}
	if (!ReloadAssets())
	{
		return false;
	}
	const FInstancedPropertyBag SavedDefault = Collection->GetMutableDefaultInstance()->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath());
	const FInstancedPropertyBag SavedStandalone = StandaloneInstance->GetInstanceParameterOverrides(FMetaHumanPaletteItemPath());
	TestTrue(TEXT("Python-authored default parameters survive disk reload"), SavedDefault.GetValueInt32(TEXT("Count")).HasValue() && SavedDefault.GetValueInt32(TEXT("Count")).GetValue() == 42);
	TestTrue(TEXT("Python-authored standalone parameters survive disk reload"), SavedStandalone.GetValueInt32(TEXT("Count")).HasValue() && SavedStandalone.GetValueInt32(TEXT("Count")).GetValue() == 42);
	TestTrue(TEXT("Python Apply and unpack retain saved Production output"), Collection->IsBuilt());
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionPythonWorkflowTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.PythonWorkflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionPythonWorkflowTest::RunTest(const FString& InParams)
{
	const FString Folder = FString::Printf(TEXT("/Game/MetaHumanEditingSessionTests/Workflow_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString PackageName = Folder + TEXT("/Workflow");
	const FString GeneratedPackageName = Folder + TEXT("/GeneratedTests/GeneratedTestAsset");
	const FString Directory = FPaths::GetPath(FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()));
	UPackage* Package = CreatePackage(*PackageName);
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone);
	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone);
	UMetaHumanCharacterTestGeneratedAsset* Principal = NewObject<UMetaHumanCharacterTestGeneratedAsset>(Package, TEXT("Principal"), RF_Public | RF_Standalone);
	UMetaHumanWardrobeItem* External = NewObject<UMetaHumanWardrobeItem>(Package, TEXT("External"), RF_Public | RF_Standalone);
	External->PrincipalAsset = FSoftObjectPath(Principal);
	Instance->SetMetaHumanCollection(Collection);
	Collection->UnpackPathMode = EMetaHumanCharacterUnpackPathMode::Absolute;
	Collection->UnpackFolderPath = Folder;
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	ON_SCOPE_EXIT
	{
		UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);
		if (IsValid(Instance))
		{
			Subsystem->ReleaseInstanceSession(Instance, true);
		}
		if (IsValid(Collection))
		{
			Subsystem->ReleaseCollectionSession(Collection, true);
		}
		TArray<UPackage*> Packages;
		for (const FString& Name : { GeneratedPackageName, PackageName })
		{
			if (UPackage* Loaded = FindPackage(nullptr, *Name))
			{
				Packages.Add(Loaded);
			}
		}
		UPackageTools::FUnloadPackageParams Unload(Packages);
		Unload.bUnloadDirtyPackages = true;
		UPackageTools::UnloadPackages(Unload);
		if (!Unload.OutErrorMessage.IsEmpty())
		{
			AddWarning(Unload.OutErrorMessage.ToString());
		}
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	};
	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	if (!TestTrue(TEXT("PythonWorkflow requires actual Python"), Python && Python->IsPythonAvailable()))
	{
		return false;
	}
	IConsoleVariable* Enforcement = IConsoleManager::Get().FindConsoleVariable(TEXT("Editor.Scripting.EnforceEditorPropertyAccess"));
	const int32 PreviousEnforcement = Enforcement->GetInt();
	Enforcement->Set(1, ECVF_SetByCode);
	ON_SCOPE_EXIT
	{
		Enforcement->Set(PreviousEnforcement, ECVF_SetByCode);
	};

	FTestSpecPair Spec = MakeSpecPair();
	TStrongObjectPtr<UMetaHumanCharacterPipelineSpecification> RuntimeSpecification(Spec.RuntimeSpec);
	TStrongObjectPtr<UMetaHumanCharacterEditorPipelineSpecification> EditorSpecification(Spec.EditorSpec);
	for (FName Slot : { FName(TEXT("A")), FName(TEXT("B")) })
	{
		Spec.AddSlot(Slot);
		Spec.EditorData(Slot).SupportedPrincipalAssetTypes.Add(UMetaHumanCharacterTestGeneratedAsset::StaticClass());
	}
	OpenTestCollectionSession(Subsystem, Collection);
	const auto BindSpecs = [Subsystem, &Collection, &Spec]()
	{
		UMetaHumanCollectionSessionHandle* Current = OpenTestCollectionSession(Subsystem, Collection);
		for (UMetaHumanCollectionPipeline* Pipeline : { Current->GetStagedPipeline(), Collection->GetMutablePipeline() })
		{
			if (UMetaHumanCharacterTestPipeline* TestPipeline = Cast<UMetaHumanCharacterTestPipeline>(Pipeline))
			{
				TestPipeline->SetPersistentSpecification(Spec.RuntimeSpec);
				CastChecked<UMetaHumanCharacterTestEditorPipeline>(TestPipeline->GetMutableEditorPipeline())->SetPersistentSpecification(Spec.EditorSpec);
			}
		}
	};
	BindSpecs();
	const FString Prelude = FString::Printf(TEXT(
		"import unreal\n"
		"collection = unreal.load_object(None, '%s.Collection')\n"
		"instance = unreal.load_object(None, '%s.Instance')\n"
		"principal = unreal.load_object(None, '%s.Principal')\n"
		"external = unreal.load_object(None, '%s.External')\n"
		"subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCollectionEditingSubsystem)\n"
		"session = subsystem.open_collection_session(collection, 'PythonTest')\n"
		"staged = session.get_staged_collection()\n"
		"def expect_error(call, fragment):\n"
		"    try:\n"
		"        call()\n"
		"    except Exception as error:\n"
		"        assert fragment.lower() in str(error).lower(), str(error)\n"
		"    else:\n"
		"        raise AssertionError('Expected error: ' + fragment)\n"
		"def pack(value):\n"
		"    result = unreal.InstancedStruct()\n"
		"    assert result.import_text(value.static_struct().get_path_name() + value.export_text())\n"
		"    return result\n"
		"def read(value, shape):\n"
		"    text = value.export_text()\n"
		"    prefix = shape.static_struct().get_path_name()\n"
		"    assert text.startswith(prefix), text\n"
		"    assert shape.import_text(text[len(prefix):])\n"
		"    return shape\n"
		), *PackageName, *PackageName, *PackageName, *PackageName);
	const auto RunPython = [this, Python, &Prelude](const TCHAR* Label, const FString& Body) -> bool
	{
		FPythonCommandEx Command;
		Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		Command.Command = Prelude + Body;
		const bool bSucceeded = Python->ExecPythonCommandEx(Command);
		if (!TestTrue(Label, bSucceeded))
		{
			AddError(Command.CommandResult);
		}
		return bSucceeded;
	};
	if (!RunPython(TEXT("Python assigns a custom pipeline class"), TEXT(
		"assert collection.get_pipeline() is None\n"
		"assert staged.get_pipeline() is None\n"
		"session.set_pipeline_from_class(unreal.MetaHumanCharacterTestPipeline)\n"
		"assert staged.get_pipeline() == session.get_staged_pipeline()\n"
		"assert session.get_staged_pipeline().get_class() == unreal.MetaHumanCharacterTestPipeline.static_class()\n")))
	{
		return false;
	}
	BindSpecs();
	int32 BusyEditRefusals = 0;
	TWeakObjectPtr<UMetaHumanCollection> CallbackSource(Collection);
	const FDelegateHandle BusyEditHandle = Collection->OnCollectionBuilt.AddLambda([this, &RunPython, &BusyEditRefusals]()
	{
		if (BusyEditRefusals == 0)
		{
			++BusyEditRefusals;
			RunPython(TEXT("Actual Python rejects supported reentrant mutations before changing staging"), TEXT(
				"busy_pipeline = session.get_staged_pipeline()\n"
				"busy_keys = staged.get_all_item_keys()\n"
				"busy_item = staged.try_find_item(busy_keys[0])\n"
				"busy_item.set_editor_property('display_name', 'Must not be silently lost')\n"
				"expect_error(lambda: session.set_pipeline_from_class(unreal.MetaHumanCharacterTestPipeline), 'busy')\n"
				"expect_error(lambda: session.set_pipeline(busy_pipeline), 'busy')\n"
				"expect_error(lambda: session.add_principal_asset('A', unreal.SoftObjectPath(principal.get_path_name())), 'busy')\n"
				"expect_error(lambda: session.add_wardrobe_item('B', external), 'busy')\n"
				"expect_error(lambda: session.remove_item(busy_keys[0]), 'busy')\n"
				"expect_error(lambda: session.update_item(busy_keys[0], busy_item), 'busy')\n"
				"expect_error(lambda: session.apply_changes(include_other_clients_changes=True), 'already applying')\n"
				"expect_error(lambda: session.discard_changes(include_other_clients_changes=True), 'busy')\n"
				"assert session.is_open()\n"
				"assert staged.get_all_item_keys() == busy_keys and session.get_staged_pipeline() == busy_pipeline\n"
				"assert str(staged.try_find_item(busy_keys[0]).get_editor_property('display_name')) != 'Must not be silently lost'\n"));
		}
	});
	ON_SCOPE_EXIT
	{
		if (CallbackSource.IsValid())
		{
			CallbackSource->OnCollectionBuilt.Remove(BusyEditHandle);
		}
	};
	if (!RunPython(TEXT("Python item CRUD, ownership, collisions and two payloads"), TEXT(
		"external.set_pipeline_from_class(unreal.MetaHumanCharacterTestItemPipeline)\n"
		"assert external.get_pipeline() is not None\n"
		"key1 = session.add_principal_asset('A', unreal.SoftObjectPath(principal.get_path_name()))\n"
		"key2 = session.add_principal_asset('A', unreal.SoftObjectPath(principal.get_path_name()))\n"
		"external_key = session.add_wardrobe_item('B', external)\n"
		"assert key1 != key2 and len(staged.get_items()) == 3\n"
		"assert len(collection.get_items()) == 0\n"
		"item = staged.try_find_item(key1)\n"
		"assert item is not None\n"
		"assert staged.try_find_item(unreal.MetaHumanPaletteItemKey()) is None\n"
		"wardrobe = item.get_editor_property('wardrobe_item')\n"
		"assert wardrobe.get_outer() == staged\n"
		"changes_before_pipeline = session.get_change_count()\n"
		"wardrobe.set_pipeline_from_class(unreal.MetaHumanCharacterTestItemPipeline)\n"
		"assert session.get_change_count() == changes_before_pipeline + 1, 'the session records a staged Wardrobe Item pipeline change'\n"
		"item.set_editor_property('display_name', 'Python internal')\n"
		"assert str(staged.try_find_item(key1).get_editor_property('display_name')) != 'Python internal'\n"
		"runtime = unreal.MetaHumanStructTransportTestBuildInput()\n"
		"runtime.set_editor_property('build_value', 31)\n"
		"editor = unreal.MetaHumanStructTransportTestBuildInput()\n"
		"editor.set_editor_property('build_value', 47)\n"
		"item.set_editor_property('pipeline_properties', pack(runtime))\n"
		"item.set_editor_property('pipeline_editor_properties', pack(editor))\n"
		"assert session.update_item(key1, item)\n"
		"copied = staged.try_find_item(key1)\n"
		"assert read(copied.get_editor_property('pipeline_properties'), unreal.MetaHumanStructTransportTestBuildInput()).get_editor_property('build_value') == 31\n"
		"assert read(copied.get_editor_property('pipeline_editor_properties'), unreal.MetaHumanStructTransportTestBuildInput()).get_editor_property('build_value') == 47\n"
		"collision = staged.try_find_item(key2)\n"
		"collision.set_editor_property('variation', key1.get_editor_property('variation'))\n"
		"expect_error(lambda: session.update_item(key2, collision), 'conflicts')\n"
		"assert len(staged.get_items()) == 3\n"
		"assert session.remove_item(key2)\n"
		"assert staged.try_find_item(key2) is None\n"
		"expect_error(lambda: session.remove_item(key2), 'not found')\n"
		"renamed = staged.try_find_item(key1)\n"
		"renamed.set_editor_property('variation', 'PythonVariation')\n"
		"assert session.update_item(key1, renamed)\n"
		"assert key1 not in staged.get_all_item_keys()\n"
		"key1 = next(key for key in staged.get_all_item_keys() if str(key.get_editor_property('variation')) == 'PythonVariation')\n"
		"assert key1 in staged.get_all_item_keys()\n"
		"default = session.get_staged_instance()\n"
		"selection = unreal.MetaHumanPipelineSlotSelection()\n"
		"selection.set_editor_properties({'slot_name': 'A', 'selected_item': key1})\n"
		"assert session.add_slot_selection(selection) and session.has_instance_edits()\n"
		"expect_error(lambda: session.add_slot_selection(selection), 'already selected')\n"
		"assert session.remove_slot_selection(selection)\n"
		"expect_error(lambda: session.remove_slot_selection(selection), 'exist')\n"
		"assert len(default.get_slot_selections()) == 0\n"
		"assert session.set_slot_selection(selection)\n"
		"assert default.get_slot_selections() == [selection]\n"
		"assert len(default.get_slot_selections()) == 1\n"
		"temporary_key = session.add_principal_asset('B', unreal.SoftObjectPath(principal.get_path_name()))\n"
		"temporary_selection = unreal.MetaHumanPipelineSlotSelection()\n"
		"temporary_selection.set_editor_properties({'slot_name': 'B', 'selected_item': temporary_key})\n"
		"assert session.add_slot_selection(temporary_selection)\n"
		"assert session.remove_item(temporary_key)\n"
		"assert default.get_slot_selections() == [selection]\n"
		"assert len(collection.get_items()) == 0\n"
		"pipeline = session.get_staged_pipeline()\n"
		"pipeline.set_editor_property('editing_safety_values', [81])\n"
		"pipeline.get_editor_property('editor_pipeline').set_editor_property('generate_test_parameters', True)\n"
		"assert session.apply_changes() and collection.is_built()\n"
		"assert collection.try_find_item(external_key).get_editor_property('wardrobe_item') == external\n"
		"assert collection.try_find_item(key1).get_editor_property('wardrobe_item').get_outer() == collection\n"
		"assert collection.try_find_item(key1).get_editor_property('wardrobe_item') != wardrobe\n"
		"committed_wardrobe = collection.try_find_item(key1).get_editor_property('wardrobe_item')\n"
		"committed_item_pipeline = committed_wardrobe.get_pipeline()\n"
		"expect_error(lambda: committed_wardrobe.set_pipeline_from_class(unreal.MetaHumanCharacterTestItemPipeline), 'open_collection_session')\n"
		"expect_error(lambda: committed_wardrobe.set_editor_property('pipeline', None), 'CanEditChange')\n"
		"expect_error(lambda: committed_wardrobe.set_editor_property('principal_asset', committed_wardrobe.get_editor_property('principal_asset')), 'CanEditChange')\n"
		"assert not hasattr(committed_wardrobe, 'add_principal_asset')\n"
		"assert committed_wardrobe.get_pipeline() == committed_item_pipeline and collection.is_built()\n"
		"external.set_pipeline_from_class(unreal.MetaHumanCharacterTestItemPipeline)\n")))
	{
		return false;
	}
	TestEqual(TEXT("Build callback exercises guarded Python reentrant mutation"), BusyEditRefusals, 1);
	const FMetaHumanCharacterPaletteItem* ExpectedItem = Collection->GetItems().FindByPredicate([](const FMetaHumanCharacterPaletteItem& Item)
	{
		return Item.SlotName == TEXT("A");
	});
	if (!TestNotNull(TEXT("Expected authored item exists after Apply"), ExpectedItem))
	{
		return false;
	}
	FMetaHumanPipelineSlotSelection ExpectedSelection;
	ExpectedSelection.SlotName = TEXT("A");
	ExpectedSelection.SelectedItem = ExpectedItem->GetItemKey();
	const auto VerifySelection = [this, &ExpectedSelection](const TCHAR* Label, const UMetaHumanInstance* Target)
	{
		const TArray<FMetaHumanPipelineSlotSelection> Selections = Target->GetSlotSelections();
		TestEqual(Label, Selections.Num(), 1);
		if (Selections.Num() == 1)
		{
			TestTrue(Label, Selections[0] == ExpectedSelection);
		}
	};
	VerifySelection(TEXT("Default Apply preserves expected selection identity"), Collection->K2_GetDefaultInstance());
	BindSpecs();
	const FStructProperty* CacheProperty = FindFProperty<FStructProperty>(UMetaHumanCollection::StaticClass(), TEXT("BuildCacheGuid"));
	if (!TestNotNull(TEXT("Cache identity is reflected for native assertions"), CacheProperty))
	{
		return false;
	}
	const FGuid BeforeCache = *CacheProperty->ContainerPtrToValuePtr<FGuid>(Collection);
	if (!RunPython(TEXT("Python selections, effective parameters and cache refresh"), TEXT(
		"shape = pack(unreal.MetaHumanStructTransportTestParameters())\n"
		"adapter = unreal.MetaHumanInstanceStructAdapter\n"
		"defaults = read(adapter.get_current_instance_parameters_as_struct(collection.get_default_instance(), unreal.MetaHumanPaletteItemPath(), shape), unreal.MetaHumanStructTransportTestParameters())\n"
		"assert defaults.get_editor_property('count') == 7 and defaults.get_editor_property('scale') == 0.25\n"
		"instance_session = subsystem.open_instance_session(instance, 'PythonTest')\n"
		"selected = session.get_staged_instance().get_slot_selections()[0]\n"
		"working_instance = instance_session.get_staged_instance()\n"
		"assert instance_session.add_slot_selection(selected)\n"
		"assert instance_session.remove_slot_selection(selected)\n"
		"assert len(working_instance.get_slot_selections()) == 0\n"
		"assert instance_session.add_slot_selection(selected) and instance_session.has_unapplied_edits()\n"
		"assert instance_session.apply_changes() and len(instance.get_slot_selections()) == 1\n"
		"assert not instance_session.is_open()\n"
		"values = unreal.MetaHumanStructTransportTestParameters()\n"
		"values.set_editor_properties({'count': 99, 'scale': 2.5, 'enabled': True, 'label': 'Overrides'})\n"
		"working_default = session.get_staged_instance()\n"
		"item_path = selected.get_selected_item_path()\n"
		"adapter.set_instance_parameter_overrides_from_struct(session, item_path, pack(values))\n"
		"assert read(adapter.get_instance_parameter_overrides_as_struct(working_default, item_path, shape), unreal.MetaHumanStructTransportTestParameters()).get_editor_property('count') == 99\n"
		"assert session.clear_instance_parameter_overrides(item_path)\n"
		"expect_error(lambda: adapter.get_instance_parameter_overrides_as_struct(working_default, item_path, shape), 'absent')\n"
		"adapter.set_instance_parameter_overrides_from_struct(session, item_path, pack(values))\n"
		"assert session.clear_all_instance_parameter_overrides()\n"
		"expect_error(lambda: adapter.get_instance_parameter_overrides_as_struct(working_default, item_path, shape), 'absent')\n"
		"adapter.set_instance_parameter_overrides_from_struct(session, unreal.MetaHumanPaletteItemPath(), pack(values))\n"
		"assert session.has_instance_edits() and not session.has_collection_edits() and collection.is_built()\n"
		"assert session.apply_changes()\n"
		"effective = read(adapter.get_current_instance_parameters_as_struct(collection.get_default_instance(), unreal.MetaHumanPaletteItemPath(), shape), unreal.MetaHumanStructTransportTestParameters())\n"
		"assert effective.get_editor_property('count') == 99 and effective.get_editor_property('scale') == 2.5\n")))
	{
		return false;
	}
	BindSpecs();
	if (!RunPython(TEXT("Python selected-item deletion respects default and standalone ownership"), TEXT(
		"selected = instance.get_slot_selections()[0]\n"
		"key = selected.get_editor_property('selected_item')\n"
		"saved_item = staged.try_find_item(key)\n"
		"item_path = selected.get_selected_item_path()\n"
		"adapter.set_instance_parameter_overrides_from_struct(session, item_path, pack(values))\n"
		"assert session.has_instance_edits()\n")))
	{
		return false;
	}
	UMetaHumanCharacterPaletteAssetEditor* WorkflowEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>(GEditor->GetEditorSubsystem<UAssetEditorSubsystem>());
	WorkflowEditor->SetObjectToEdit(Collection);
	AddExpectedError(TEXT("Failed to assemble MetaHuman Instance"), EAutomationExpectedErrorFlags::Contains, 1, false);
	WorkflowEditor->Initialize();
	FMetaHumanCharacterPaletteEditorToolkit* WorkflowToolkit = static_cast<FMetaHumanCharacterPaletteEditorToolkit*>(WorkflowEditor->GetToolkitForTesting());
	if (!TestNotNull(TEXT("Python workflow opens the shared Collection toolkit"), WorkflowToolkit))
	{
		return false;
	}
	bool bWorkflowEditorOpen = true;
	ON_SCOPE_EXIT
	{
		if (bWorkflowEditorOpen)
		{
			WorkflowToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
			Subsystem->ReleaseCollectionSession(Collection, true);
		}
	};
	TestTrue(TEXT("Actual UI can select the Python-authored item"), WorkflowToolkit->GetItemsViewForTesting()->SelectItemForTesting(ExpectedSelection.SelectedItem));
	WorkflowToolkit->GetItemsViewForTesting()->DeleteSelectedItemForTesting();
	if (!RunPython(TEXT("Python reads actual UI deletion, applies, saves and restores authoring"), TEXT(
		"assert session.get_staged_instance().get_slot_selections() == []\n"
		"expect_error(lambda: adapter.get_instance_parameter_overrides_as_struct(session.get_staged_instance(), item_path, shape), 'absent')\n"
		"assert instance.get_slot_selections() == [selected] and key in collection.get_all_item_keys()\n"
		"assert session.get_change_count() > 0\n"
		"expect_error(session.apply_changes, 'the user')\n"
		"assert session.apply_changes(True)\n"
		"assert key not in collection.get_all_item_keys() and instance.get_slot_selections() == [selected]\n"
		"assert unreal.EditorAssetLibrary.save_loaded_asset(instance)\n"
		"assert instance.get_slot_selections() == []\n"
		"session = subsystem.open_collection_session(collection, 'PythonTest')\n"
		"staged = session.get_staged_collection()\n"
		"new_key = session.add_principal_asset('A', unreal.SoftObjectPath(principal.get_path_name()))\n"
		"restored_wardrobe = staged.try_find_item(new_key).get_editor_property('wardrobe_item')\n"
		"restored_wardrobe.set_pipeline_from_class(unreal.MetaHumanCharacterTestItemPipeline)\n"
		"restored_item = staged.try_find_item(new_key)\n"
		"for property_name in ('variation', 'display_name', 'pipeline_properties', 'pipeline_editor_properties'):\n"
		"    restored_item.set_editor_property(property_name, saved_item.get_editor_property(property_name))\n"
		"assert session.update_item(new_key, restored_item)\n"
		"assert session.add_slot_selection(selected)\n"
		"assert session.apply_changes()\n"
		"standalone_session = subsystem.open_instance_session(instance, 'PythonTest')\n"
		"assert standalone_session.add_slot_selection(selected)\n"
		"assert standalone_session.apply_changes()\n"
		"assert not standalone_session.is_open()\n")))
	{
		return false;
	}
	// Keep the shared script workspace alive for the remaining Python checks; the test's outer cleanup force-releases it.
	WorkflowToolkit->CloseWindow(EAssetEditorCloseReason::EditorRefreshRequested);
	bWorkflowEditorOpen = false;
	VerifySelection(TEXT("Default Apply retains expected selection identity"), Collection->K2_GetDefaultInstance());
	VerifySelection(TEXT("Standalone Apply retains expected selection identity"), Instance);
	TestEqual(TEXT("Default-Instance-only Apply preserves committed cache identity"), *CacheProperty->ContainerPtrToValuePtr<FGuid>(Collection), BeforeCache);
	BindSpecs();
	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(true);
	if (!RunPython(TEXT("Failed Python Apply leaves committed contents unbuilt and retains staging"), TEXT(
		"assert not session.has_unapplied_edits()\n"
		"session.get_staged_pipeline().set_editor_property('editing_safety_values', [92])\n"
		"assert session.has_collection_edits(), 'set_editor_property on staging did not dirty the session'\n"
		"expect_error(session.apply_changes, 'Production build failed')\n"
		"assert not collection.is_built() and session.has_unapplied_edits()\n"
		"assert session.get_staged_pipeline().get_editor_property('editing_safety_values') == [92]\n"
		"assert collection.get_pipeline().get_editor_property('editing_safety_values') == [92]\n"
		"assert unreal.EditorAssetLibrary.save_loaded_asset(collection)\n")))
	{
		return false;
	}
	UMetaHumanCharacterTestEditorPipeline::SetShouldFailBuild(false);
	// Reload failed output before retry, proving saving never manufactures a build.
	Subsystem->ReleaseCollectionSession(Collection, true);
	FText ReloadError;
	if (!TestTrue(TEXT("Failed Python Apply is reloaded from disk"), UPackageTools::ReloadPackages({ Package }, ReloadError, EReloadPackagesInteractionMode::AssumePositive)))
	{
		AddError(ReloadError.ToString());
		return false;
	}
	Collection = LoadObject<UMetaHumanCollection>(nullptr, *(PackageName + TEXT(".Collection")));
	Instance = LoadObject<UMetaHumanInstance>(nullptr, *(PackageName + TEXT(".Instance")));
	if (!TestNotNull(TEXT("Failed Apply saved the Collection"), Collection)
		|| !TestNotNull(TEXT("Failed Apply saved the standalone Instance"), Instance))
	{
		return false;
	}
	Package = Collection->GetOutermost();
	TestFalse(TEXT("Failed Apply saved an explicitly unbuilt Collection"), Collection->IsBuilt());
	TestTrue(TEXT("Failed Apply saved newly committed pipeline settings"), CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues == TArray<int32>({ 92 }));
	VerifySelection(TEXT("Default selection identity survives failed-Apply save/reload"), Collection->K2_GetDefaultInstance());
	VerifySelection(TEXT("Standalone selection identity survives save/reload"), Instance);
	BindSpecs();
	if (!RunPython(TEXT("Python retry builds generated output and unpacks the real asset"), TEXT(
		"session.get_staged_pipeline().get_editor_property('editor_pipeline').set_editor_property('generate_test_asset', True)\n"
		"assert session.has_collection_edits(), 'nested editor pipeline edit did not dirty the session'\n"
		"assert session.apply_changes() and collection.is_built()\n"
		"asset = unreal.MetaHumanCharacterTestEditorPipeline.get_generated_test_asset(collection)\n"
		"assert asset is not None and asset.get_outer() == collection\n"
		"assert asset.get_editor_property('value') == 123\n"
		"assert subsystem.unpack_collection(collection)\n"
		"assert asset == unreal.MetaHumanCharacterTestEditorPipeline.get_generated_test_asset(collection)\n"
		"assert asset.get_outer() != collection and asset.get_path_name().endswith('/GeneratedTests/GeneratedTestAsset.GeneratedTestAsset')\n"
		"assert unreal.EditorAssetLibrary.save_loaded_asset(asset)\n"
		"assert unreal.EditorAssetLibrary.save_loaded_asset(collection)\n"
		"expect_error(lambda: session.set_pipeline_from_class(unreal.MetaHumanCharacterTestPipeline), 'applied')\n")))
	{
		return false;
	}
	UPackage* GeneratedPackage = FindPackage(nullptr, *GeneratedPackageName);
	if (!TestNotNull(TEXT("Normal unpack created the expected generated asset package"), GeneratedPackage)
		|| !TestTrue(TEXT("Collection and unpacked output reload together"), UPackageTools::ReloadPackages({ Package, GeneratedPackage }, ReloadError, EReloadPackagesInteractionMode::AssumePositive)))
	{
		return false;
	}
	Collection = LoadObject<UMetaHumanCollection>(nullptr, *(PackageName + TEXT(".Collection")));
	Instance = LoadObject<UMetaHumanInstance>(nullptr, *(PackageName + TEXT(".Instance")));
	if (!TestNotNull(TEXT("Reloaded Collection remains present"), Collection)
		|| !TestNotNull(TEXT("Reloaded standalone Instance remains present"), Instance))
	{
		return false;
	}
	TestEqual(TEXT("Saved Collection retains both authored items"), Collection->GetItems().Num(), 2);
	VerifySelection(TEXT("Saved default Instance retains expected selection identity"), Collection->K2_GetDefaultInstance());
	VerifySelection(TEXT("Saved standalone Instance retains expected selection identity"), Instance);
	int32 MatchingItems = 0;
	for (const FMetaHumanCharacterPaletteItem& Item : Collection->GetItems())
	{
		if (Item.GetItemKey() == ExpectedSelection.SelectedItem)
		{
			++MatchingItems;
			TestEqual(TEXT("Saved internal item retains its display name"), Item.DisplayName.ToString(), FString(TEXT("Python internal")));
			TestTrue(TEXT("Saved internal Wardrobe is owned by the Collection"), Item.WardrobeItem && Item.WardrobeItem->GetOuter() == Collection);
			const FMetaHumanStructTransportTestBuildInput* RuntimePayload = Item.PipelineProperties.GetPtr<FMetaHumanStructTransportTestBuildInput>();
			const FMetaHumanStructTransportTestBuildInput* EditorPayload = Item.PipelineEditorProperties.GetPtr<FMetaHumanStructTransportTestBuildInput>();
			TestTrue(TEXT("Runtime payload survives disk reload"), RuntimePayload && RuntimePayload->BuildValue == 31);
			TestTrue(TEXT("Editor payload survives disk reload"), EditorPayload && EditorPayload->BuildValue == 47);
		}
	}
	TestEqual(TEXT("Exactly one saved internal item is checked for both payloads"), MatchingItems, 1);
	UMetaHumanCharacterTestGeneratedAsset* Generated = UMetaHumanCharacterTestEditorPipeline::GetGeneratedTestAsset(Collection);
	TestNotNull(TEXT("Reloaded Collection references unpacked output"), Generated);
	if (Generated)
	{
		TestEqual(TEXT("Unpacked output persists its value"), Generated->Value, 123);
		TestEqual(TEXT("Unpacked output reloads from its own package"), Generated->GetOutermost()->GetName(), GeneratedPackageName);
	}
	TestTrue(TEXT("Retry and unpack preserve saved Production output"), Collection->IsBuilt());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanCollectionSessionLifecycleTest,
	"MetaHuman.Creator.Collection.SessionLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanCollectionSessionLifecycleTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanSessionLifecycle_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	const FString AgentLabel(TEXT("Agent"));
	const FString& UserKey = UMetaHumanEditingSessionBase::UserClientKey;
	const FProperty* ValuesProperty = FindFProperty<FProperty>(UMetaHumanCharacterTestPipeline::StaticClass(), TEXT("EditingSafetyValues"));
	UTEST_NOT_NULL("The test pipeline exposes an editable property", ValuesProperty);
	// Writes a staged pipeline property the way Details or set_editor_property does, with a property-change event.
	const auto WriteStagedPipeline = [ValuesProperty](UMetaHumanCollectionPipeline* Pipeline, int32 Value)
	{
		CastChecked<UMetaHumanCharacterTestPipeline>(Pipeline)->EditingSafetyValues = { Value };
		FPropertyChangedEvent Event(const_cast<FProperty*>(ValuesProperty));
		Pipeline->PostEditChangeProperty(Event);
	};

	// A script client's edits are attributed to it.
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> Agent(Subsystem->OpenCollectionSession(Collection, AgentLabel));
	UTEST_TRUE("A script client opens a handle", Agent.IsValid() && Agent->IsOpen());
	TestTrue(TEXT("Opening is idempotent per label"), Subsystem->OpenCollectionSession(Collection, AgentLabel) == Agent.Get());
	TStrongObjectPtr<UMetaHumanCollectionEditingSession> Session(Agent->GetSession());
	Agent->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	// Same frame as the handle call, so the unscoped write is the agent's too.
	WriteStagedPipeline(Agent->GetStagedPipeline(), 1);
	TestEqual(TEXT("Handle operations and same-frame writes count as distinct changes by the client"), Agent->GetChangeCount(), 2);
	TestTrue(TEXT("The agent is shown as working on the asset"), Session->GetActiveScriptClientsWithChanges() == TArray<FString>({ AgentLabel }));

	// The user's edits are attributed to the user, and guard the agent's Apply and Discard.
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> User(Subsystem->OpenCollectionSessionHandle(Collection, EMetaHumanSessionClientKind::Interactive, TEXT("Asset Editor")));
	UTEST_TRUE("The user opens an interactive handle on the same session", User.IsValid() && User->GetSession() == Session.Get());
	User->NotifyStagedCollectionModified();
	TestEqual(TEXT("The user's edit is attributed to the user"), Session->GetChangeCount(UserKey), 1);
	const TValueOrError<void, FText> GuardedApply = Agent->TryApplyChanges();
	TestTrue(TEXT("A script Apply refuses while the user has unapplied changes"), GuardedApply.HasError() && GuardedApply.GetError().ToString().Contains(TEXT("the user")));
	TestTrue(TEXT("A script Discard refuses while the user has unapplied changes"), Agent->TryDiscardChanges().HasError());
	TestTrue(TEXT("Refused operations keep the edits and the handle"), Session->HasUnappliedEdits() && Agent->IsOpen());


	// Closing a script handle leaves its edits waiting for review.
	Agent->Close();
	TestFalse(TEXT("Close closes the handle"), Agent->IsOpen());
	TestTrue(TEXT("The agent's edits stay staged after it closes its handle"), Session->IsActive() && Session->HasUnappliedEdits());
	TestTrue(TEXT("The closed agent's edits are shown as waiting for review"), Session->GetDepartedScriptClientsWithChanges() == TArray<FString>({ AgentLabel }));
	TestTrue(TEXT("A closed agent is no longer shown as working"), Session->GetActiveScriptClientsWithChanges().IsEmpty());
	Agent.Reset(Subsystem->OpenCollectionSession(Collection, AgentLabel));
	TestEqual(TEXT("Reopening with the same label recovers the client's attributions"), Agent->GetChangeCount(), 2);

	// The user's Apply commits everything and closes script handles, but not the user's.
	UMetaHumanCollectionPipeline* PipelineBeforeApply = Agent->GetStagedPipeline();
	UTEST_TRUE("The user's Apply includes every client's edits", User->TryApplyChanges().HasValue());
	TestFalse(TEXT("A successful Apply closes script handles"), Agent->IsOpen());
	TestTrue(TEXT("A successful Apply keeps interactive handles open"), User->IsOpen());
	TestEqual(TEXT("A successful Apply forgets attributions"), Session->GetChangeCount(UserKey) + Session->GetChangeCount(AgentLabel), 0);
	AddExpectedError(TEXT("the session's edits were applied"), EAutomationExpectedErrorFlags::Contains, -1, false);
	TestNull(TEXT("A closed handle refuses to hand out staged objects"), Agent->GetStagedCollection());

	// Writes to staging replaced by Apply are reported, not attributed.
	TestTrue(TEXT("Apply replaced the staged pipeline"), User->GetStagedPipeline() != PipelineBeforeApply);
	AddExpectedError(TEXT("no longer in use"), EAutomationExpectedErrorFlags::Contains, 2);
	WriteStagedPipeline(PipelineBeforeApply, 2);
	TestFalse(TEXT("A write to replaced staging doesn't dirty the session"), Session->HasUnappliedEdits());

	// The session outlives the agent's handle while it has unattended edits, and reports writes made outside any handle.
	Agent.Reset(Subsystem->OpenCollectionSession(Collection, AgentLabel));
	Agent->NotifyStagedCollectionModified();
	Agent->Close();
	User->Close();
	TestTrue(TEXT("A dirty session without handles stays registered for review"), Subsystem->FindCollectionSession(Collection) == Session.Get());
	AddExpectedError(TEXT("changed outside any session handle"), EAutomationExpectedErrorFlags::Contains, 2);
	WriteStagedPipeline(Session->GetStagedPipeline(), 3);
	TestEqual(TEXT("A write with no handle in use and no user connected is external"), Session->GetChangeCount(UMetaHumanEditingSessionBase::ExternalClientKey), 1);
	Agent.Reset(Subsystem->OpenCollectionSession(Collection, AgentLabel));
	AddExpectedMessage(TEXT("changed outside any session handle since the last call"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	Agent->GetStagedCollection();
	TestTrue(TEXT("The external write keeps the agent's Discard guarded"), Agent->TryDiscardChanges().HasError());
	UTEST_TRUE("The agent can explicitly include other clients' changes", Agent->TryDiscardChanges(/*bIncludeOtherClientsChanges=*/ true).HasValue());
	TestNull(TEXT("A clean session with no open handle is released"), Subsystem->FindCollectionSession(Collection));
	TestFalse(TEXT("The released session is inactive"), Session->IsActive());

	// A write to a released session's staging is reported by the first handle call on the asset's next session.
	AddExpectedError(TEXT("no longer in use"), EAutomationExpectedErrorFlags::Contains, 1);
	WriteStagedPipeline(Session->GetStagedPipeline(), 4);
	Agent.Reset(Subsystem->OpenCollectionSession(Collection, AgentLabel));
	AddExpectedMessage(TEXT("no longer in use"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Agent->GetStagedCollection();
	TestTrue(TEXT("A write to released staging doesn't dirty the next session"), !Agent->HasUnappliedEdits());
	Agent->Close();

	// Garbage collection closes idle script handles and releases sessions nobody uses.
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> Idle(Subsystem->OpenCollectionSession(Collection, TEXT("Idle")));
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> Busy(Subsystem->OpenCollectionSession(Collection, AgentLabel));
	Busy->NotifyStagedCollectionModified();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("Garbage collection closes a script handle without changes"), Idle->IsOpen());
	TestTrue(TEXT("Garbage collection keeps a script handle with changes"), Busy->IsOpen());
	UTEST_TRUE("The working agent can discard its own edits", Busy->TryDiscardChanges().HasValue());
	TestNull(TEXT("Discarding the last edits releases the unused session"), Subsystem->FindCollectionSession(Collection));
	TStrongObjectPtr<UMetaHumanCollectionSessionHandle> LateIdle(Subsystem->OpenCollectionSession(Collection, AgentLabel));
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestNull(TEXT("Garbage collection releases a session whose only handle was idle"), Subsystem->FindCollectionSession(Collection));
	TestFalse(TEXT("The idle handle reports why it closed"), LateIdle->IsOpen());

	// An Undo that changes the committed Instance under staged edits blocks Apply until the caller overwrites it.
	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone | RF_Transactional);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseInstanceSession(Instance, true);
	};
	FProperty* CookProperty = FindFProperty<FProperty>(UMetaHumanInstance::StaticClass(), TEXT("ShouldCookAsAssembled"));
	UTEST_NOT_NULL("The Instance exposes its cook behavior", CookProperty);
	const uint8 OriginalCook = *CookProperty->ContainerPtrToValuePtr<uint8>(Instance);
	const uint8 EditedCook = OriginalCook == static_cast<uint8>(EMetaHumanInstanceCookBehavior::No)
		? static_cast<uint8>(EMetaHumanInstanceCookBehavior::Yes)
		: static_cast<uint8>(EMetaHumanInstanceCookBehavior::No);
	TStrongObjectPtr<UMetaHumanInstanceSessionHandle> InstanceUser(Subsystem->OpenInstanceSessionHandle(Instance, EMetaHumanSessionClientKind::Interactive, TEXT("Asset Editor")));
	UTEST_TRUE("The user opens an Instance session", InstanceUser.IsValid() && InstanceUser->IsOpen());
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "CommittedInstanceUndo", "Edit committed Instance"));
		Instance->Modify();
		*CookProperty->ContainerPtrToValuePtr<uint8>(Instance) = EditedCook;
	}
	UMetaHumanInstance* StagedInstance = InstanceUser->GetStagedInstance();
	*CookProperty->ContainerPtrToValuePtr<uint8>(StagedInstance) = EditedCook;
	FPropertyChangedEvent CookEvent(CookProperty);
	StagedInstance->PostEditChangeProperty(CookEvent);
	UTEST_TRUE("The staged Instance has an unapplied edit", InstanceUser->HasUnappliedEdits());
	UTEST_TRUE("The committed Instance edit undoes", GEditor->UndoTransaction());
	UTEST_TRUE("Undoing the committed Instance under staged edits is a conflict", InstanceUser->GetSession()->HasUndoConflict());
	const TValueOrError<void, FText> NativeInstanceConflict = InstanceUser->TryApplyChanges(/*bIncludeOtherClientsChanges=*/ true);
	TestTrue(TEXT("Native Instance Apply refuses an undo conflict without explicit overwrite"), NativeInstanceConflict.HasError());
	TestTrue(TEXT("Refused native Instance Apply retains staged edits and the handle"), InstanceUser->IsOpen() && InstanceUser->HasUnappliedEdits());
	const TValueOrError<void, FText> NativeInstanceOverwrite = InstanceUser->TryApplyChanges(
		/*bIncludeOtherClientsChanges=*/ true,
		/*bOverwriteUndoConflict=*/ true);
	TestTrue(TEXT("Native Instance Apply explicitly overwrites the undo conflict"), NativeInstanceOverwrite.HasValue());
	TestEqual(TEXT("Overwriting commits the staged edit over the undone value"), *CookProperty->ContainerPtrToValuePtr<uint8>(Instance), EditedCook);
	TestFalse(TEXT("Overwriting clears the Instance conflict"), InstanceUser->GetSession()->HasUndoConflict() || InstanceUser->HasUnappliedEdits());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMetaHumanClosedSessionHandleLifetimeTest,
	"MetaHuman.Creator.Collection.ClosedSessionHandleLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanClosedSessionHandleLifetimeTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanClosedSessionHandle_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
		Subsystem->ReleaseInstanceSession(Instance, true);
	};

	for (const bool bCloseExplicitly : { true, false })
	{
		TStrongObjectPtr<UMetaHumanCollectionSessionHandle> CollectionHandle(Subsystem->OpenCollectionSession(Collection, TEXT("LifetimeTest")));
		TStrongObjectPtr<UMetaHumanInstanceSessionHandle> InstanceHandle(Subsystem->OpenInstanceSession(Instance, TEXT("LifetimeTest")));
		UTEST_TRUE("Both session handles open", CollectionHandle.IsValid() && InstanceHandle.IsValid());
		TestTrue(TEXT("Collection handles live under the transient package"), CollectionHandle->GetOuter() == GetTransientPackage());
		TestTrue(TEXT("Instance handles live under the transient package"), InstanceHandle->GetOuter() == GetTransientPackage());
		const TWeakObjectPtr<UMetaHumanCollectionEditingSession> CollectionSession(CollectionHandle->GetSession());
		const TWeakObjectPtr<UMetaHumanInstanceEditingSession> InstanceSession(InstanceHandle->GetSession());
		const TWeakObjectPtr<UMetaHumanCollection> StagedCollection(CollectionHandle->GetStagedCollection());
		const TWeakObjectPtr<UMetaHumanInstance> StagedDefaultInstance(CollectionHandle->GetStagedInstance());
		const TWeakObjectPtr<UMetaHumanInstance> StagedInstance(InstanceHandle->GetStagedInstance());
		TestFalse(TEXT("The staged Collection isn't independently kept alive"), StagedCollection->HasAnyFlags(RF_Standalone));
		TestFalse(TEXT("The staged default Instance isn't independently kept alive"), StagedDefaultInstance->HasAnyFlags(RF_Standalone));
		TestFalse(TEXT("The staged standalone Instance isn't independently kept alive"), StagedInstance->HasAnyFlags(RF_Standalone));
		TestTrue(TEXT("The source Collection retains its asset lifetime"), Collection->HasAnyFlags(RF_Standalone));
		TestTrue(TEXT("The source Instance retains its asset lifetime"), Instance->HasAnyFlags(RF_Standalone));

		if (bCloseExplicitly)
		{
			CollectionHandle->Close();
			InstanceHandle->Close();
		}
		else
		{
			UTEST_TRUE("Collection Discard closes its script handle", CollectionHandle->TryDiscardChanges().HasValue());
			UTEST_TRUE("Instance Discard closes its script handle", InstanceHandle->TryDiscardChanges().HasValue());
		}
		TestFalse(TEXT("The Collection handle is closed"), CollectionHandle->IsOpen());
		TestFalse(TEXT("The Instance handle is closed"), InstanceHandle->IsOpen());
		TestNull(TEXT("The Collection session was released"), Subsystem->FindCollectionSession(Collection));
		TestNull(TEXT("The Instance session was released"), Subsystem->FindInstanceSession(Instance));

		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		TestFalse(TEXT("A retained closed Collection handle doesn't retain its session"), CollectionSession.IsValid());
		TestFalse(TEXT("A retained closed Instance handle doesn't retain its session"), InstanceSession.IsValid());
		TestFalse(TEXT("A retained closed Collection handle doesn't retain its staged Collection"), StagedCollection.IsValid());
		TestFalse(TEXT("A retained closed Collection handle doesn't retain its staged default Instance"), StagedDefaultInstance.IsValid());
		TestFalse(TEXT("A retained closed Instance handle doesn't retain its staged Instance"), StagedInstance.IsValid());

		TestNull(TEXT("The retained Collection handle refuses access to staging"), CollectionHandle->GetStagedCollection());
		TestNull(TEXT("The retained Instance handle refuses access to staging"), InstanceHandle->GetStagedInstance());
	}
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanPythonHandleEditUndoTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.PythonHandleEditUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanPythonHandleEditUndoTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanPythonHandleEditUndo_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* User = OpenTestCollectionSession(Subsystem, Collection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	User->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	FTestSpecPair Specs = MakeSpecPair();
	const FName SlotName(TEXT("PythonGroupedUndoSlot"));
	Specs.AddSlot(SlotName);
	Specs.EditorData(SlotName).SupportedPrincipalAssetTypes.Add(UStaticMesh::StaticClass());
	UMetaHumanCharacterTestPipeline* Pipeline = CastChecked<UMetaHumanCharacterTestPipeline>(User->GetStagedPipeline());
	Pipeline->SetSpecification(Specs.RuntimeSpec);
	CastChecked<UMetaHumanCharacterTestEditorPipeline>(Pipeline->GetMutableEditorPipeline())->SetSpecification(Specs.EditorSpec);

	const int32 InitialItemCount = User->GetStagedCollection()->GetItems().Num();
	const FString Script = FString::Printf(TEXT(
		"collection = unreal.find_object(None, '%s')\n"
		"agent = subsystem.open_collection_session(collection, 'PythonGroupedUndo')\n"
		"with unreal.ScopedEditorTransaction('Python agent grouped edit'):\n"
		"    agent.add_principal_asset('%s', unreal.SoftObjectPath('%s'))\n"
		"    agent.add_principal_asset('%s', unreal.SoftObjectPath('%s'))\n"
		"    agent.get_staged_pipeline().set_editor_property('EditingSafetyValues', [7])\n"),
		*Collection->GetPathName(),
		*SlotName.ToString(), *NewObject<UStaticMesh>(Package, TEXT("PythonMeshA"))->GetPathName(),
		*SlotName.ToString(), *NewObject<UStaticMesh>(Package, TEXT("PythonMeshB"))->GetPathName());
	if (!TestTrue(TEXT("Python handle edits run inside the grouped transaction"), RunTestPython(*this, TEXT("The grouped Python edit runs"), Script)))
	{
		return false;
	}
	TestEqual(TEXT("The Python script adds both items"), User->GetStagedCollection()->GetItems().Num(), InitialItemCount + 2);
	TestTrue(TEXT("The Python script writes the staged Pipeline property"), Pipeline->EditingSafetyValues == TArray<int32>({ 7 }));
	TestTrue(TEXT("The grouped Python edit undoes in one native Undo"), GEditor->UndoTransaction());
	TestEqual(TEXT("One Undo removes both Python-added items"), User->GetStagedCollection()->GetItems().Num(), InitialItemCount);
	TestTrue(TEXT("One Undo reverts the Python direct property write"), Pipeline->EditingSafetyValues != TArray<int32>({ 7 }));
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanPythonSessionLifecycleTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.PythonSessionLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanPythonSessionLifecycleTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanPythonSessionLifecycle_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UMetaHumanCollectionSessionHandle* User = OpenTestCollectionSession(Subsystem, Collection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	User->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	TestTrue(TEXT("The interactive client has unapplied Collection edits"), User->HasUnappliedEdits());
	const FString CollectionScript = FString::Printf(TEXT(
		"collection = unreal.find_object(None, '%s')\n"
		"agent = subsystem.open_collection_session(collection, 'PythonGuardedAgent')\n"
		"expect_error(lambda: agent.apply_changes(), 'include_other_clients_changes=True')\n"
		"expect_error(lambda: agent.discard_changes(), 'include_other_clients_changes=True')\n"
		"assert agent.is_open() and agent.has_unapplied_edits()\n"), *Collection->GetPathName());
	if (!TestTrue(TEXT("Python Apply and Discard respect another client's edits"), RunTestPython(*this, TEXT("Python Collection client guard"), CollectionScript)))
	{
		return false;
	}
	TestTrue(TEXT("Refused Python operations leave the native Collection edits staged"), User->HasUnappliedEdits());

	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanInstanceSessionHandle* InstanceUser = OpenTestInstanceSession(Subsystem, Instance);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseInstanceSession(Instance, true);
	};
	FProperty* CookProperty = FindFProperty<FProperty>(UMetaHumanInstance::StaticClass(), TEXT("ShouldCookAsAssembled"));
	if (!TestNotNull(TEXT("The Instance exposes its cook behavior"), CookProperty))
	{
		return false;
	}
	const uint8 OriginalCook = *CookProperty->ContainerPtrToValuePtr<uint8>(Instance);
	const uint8 EditedCook = OriginalCook == static_cast<uint8>(EMetaHumanInstanceCookBehavior::No)
		? static_cast<uint8>(EMetaHumanInstanceCookBehavior::Yes)
		: static_cast<uint8>(EMetaHumanInstanceCookBehavior::No);
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "PythonCommittedInstanceUndo", "Edit committed Instance for Python conflict"));
		Instance->Modify();
		*CookProperty->ContainerPtrToValuePtr<uint8>(Instance) = EditedCook;
	}
	UMetaHumanInstance* StagedInstance = InstanceUser->GetStagedInstance();
	*CookProperty->ContainerPtrToValuePtr<uint8>(StagedInstance) = EditedCook;
	FPropertyChangedEvent CookEvent(CookProperty);
	StagedInstance->PostEditChangeProperty(CookEvent);
	TestTrue(TEXT("The Instance session has staged edits before source Undo"), InstanceUser->HasUnappliedEdits());
	TestTrue(TEXT("The committed Instance edit undoes"), GEditor->UndoTransaction());
	TestTrue(TEXT("Source Undo creates the expected Instance conflict"), InstanceUser->HasUndoConflict());
	const FString InstanceScript = FString::Printf(TEXT(
		"instance = unreal.find_object(None, '%s')\n"
		"agent = subsystem.open_instance_session(instance, 'PythonInstanceConflict')\n"
		"expect_error(lambda: agent.apply_changes(include_other_clients_changes=True), 'overwrite_undo_conflict=True')\n"
		"assert agent.is_open() and agent.has_unapplied_edits()\n"
		"assert agent.apply_changes(include_other_clients_changes=True, overwrite_undo_conflict=True)\n"
		"assert not agent.is_open()\n"), *Instance->GetPathName());
	if (!TestTrue(TEXT("Python Instance Apply requires explicit conflict overwrite"), RunTestPython(*this, TEXT("Python Instance undo conflict"), InstanceScript)))
	{
		return false;
	}
	TestEqual(TEXT("Python overwrite commits the staged Instance value"), *CookProperty->ContainerPtrToValuePtr<uint8>(Instance), EditedCook);
	TestFalse(TEXT("Python overwrite clears the native Instance conflict"), InstanceUser->HasUndoConflict() || InstanceUser->HasUnappliedEdits());
	Subsystem->ReleaseInstanceSession(Instance, true);
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanPythonUndoConflictTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.PythonUndoConflicts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanPythonUndoConflictTest::RunTest(const FString& InParams)
{
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanPythonUndoConflict_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("CommittedConflict"), RF_Public | RF_Standalone | RF_Transactional);
	Collection->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline())->EditingSafetyValues = { 30 };
	Collection->Build(FInstancedStruct(), UMetaHumanCollection::FOnBuildComplete());
	UMetaHumanCollectionSessionHandle* User = OpenTestCollectionSession(Subsystem, Collection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
	};
	UMetaHumanCharacterTestPipeline* SourcePipeline = CastChecked<UMetaHumanCharacterTestPipeline>(Collection->GetMutablePipeline());
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "PythonCommittedPipelineUndo", "Edit committed Pipeline for Python conflict"));
		SourcePipeline->Modify();
		SourcePipeline->EditingSafetyValues = { 40 };
	}
	TestTrue(TEXT("Committed Pipeline edit undoes"), GEditor->UndoTransaction());
	TestTrue(TEXT("Committed Pipeline edit redoes"), GEditor->RedoTransaction());
	CastChecked<UMetaHumanCharacterTestPipeline>(User->GetStagedPipeline())->EditingSafetyValues = { 50 };
	User->NotifyStagedCollectionModified();
	TestTrue(TEXT("The staged edit exists before the conflicting source Undo"), User->HasUnappliedEdits());
	TestTrue(TEXT("Committed Pipeline Undo under staged edits succeeds"), GEditor->UndoTransaction());
	TestTrue(TEXT("The expected committed undo conflict exists"), User->HasUndoConflict());
	const FString CommittedScript = FString::Printf(TEXT(
		"collection = unreal.find_object(None, '%s')\n"
		"agent = subsystem.open_collection_session(collection, 'PythonCommittedConflict')\n"
		"expect_error(lambda: agent.apply_changes(include_other_clients_changes=True), 'overwrite_undo_conflict=True')\n"
		"assert agent.is_open() and agent.has_unapplied_edits()\n"
		"agent.close()\n"), *Collection->GetPathName());
	if (!TestTrue(TEXT("Python cannot silently overwrite committed Undo"), RunTestPython(*this, TEXT("Python committed Undo conflict"), CommittedScript)))
	{
		return false;
	}
	TestTrue(TEXT("Rejected Python Apply preserves the native conflict"), User->HasUndoConflict() && User->HasUnappliedEdits());
	Subsystem->ReleaseCollectionSession(Collection, true);

	UMetaHumanCollection* RetiredCollection = NewObject<UMetaHumanCollection>(Package, TEXT("RetiredConflict"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionSessionHandle* RetiredUser = OpenTestCollectionSession(Subsystem, RetiredCollection);
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(RetiredCollection, true);
	};
	RetiredUser->SetPipelineFromClass(UMetaHumanCharacterTestPipeline::StaticClass());
	if (!TestTrue(TEXT("The retired-graph fixture applies its initial Pipeline"), RetiredUser->ApplyChanges()))
	{
		return false;
	}
	UMetaHumanCharacterTestPipeline* RetiredPipeline = CastChecked<UMetaHumanCharacterTestPipeline>(RetiredUser->GetStagedPipeline());
	{
		const FScopedTransaction Transaction(NSLOCTEXT("MetaHumanCollectionTests", "PythonRetiredGraphUndo", "Edit staged Pipeline before Discard"));
		RetiredPipeline->Modify();
		RetiredPipeline->EditingSafetyValues = { 61 };
		RetiredUser->NotifyStagedCollectionModified();
	}
	TestTrue(TEXT("Discard replaces the staging graph"), RetiredUser->DiscardChanges() && RetiredUser->GetStagedPipeline() != RetiredPipeline);
	TestTrue(TEXT("Undo of the retired graph succeeds"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo of the retired graph creates the expected conflict"), RetiredUser->HasUndoConflict()
		&& RetiredUser->GetSession()->HasRetiredStagingGraphConflict());
	const FString RetiredScript = FString::Printf(TEXT(
		"collection = unreal.find_object(None, '%s')\n"
		"agent = subsystem.open_collection_session(collection, 'PythonRetiredConflict')\n"
		"expect_error(lambda: agent.apply_changes(include_other_clients_changes=True), 'earlier version of the staged Collection')\n"
		"assert agent.is_open()\n"
		"assert agent.apply_changes(include_other_clients_changes=True, overwrite_undo_conflict=True)\n"
		"assert not agent.is_open()\n"), *RetiredCollection->GetPathName());
	if (!TestTrue(TEXT("Python explicitly opts into overwriting a retired graph conflict"), RunTestPython(*this, TEXT("Python retired graph conflict"), RetiredScript)))
	{
		return false;
	}
	TestFalse(TEXT("Python overwrite clears the retired graph conflict"), RetiredUser->HasUndoConflict() || RetiredUser->HasUnappliedEdits());
	TestTrue(TEXT("Python overwrite leaves the Collection rebuilt"), RetiredCollection->IsBuilt());
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FMetaHumanPythonClosedSessionHandleLifetimeTest,
	FMetaHumanPythonAutomationTestBase,
	"MetaHuman.Creator.Collection.PythonClosedSessionHandleLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter);

bool FMetaHumanPythonClosedSessionHandleLifetimeTest::RunTest(const FString& InParams)
{
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Engine/Transient/MetaHumanPythonClosedHandle_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UMetaHumanCollection* Collection = NewObject<UMetaHumanCollection>(Package, TEXT("Collection"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanInstance* Instance = NewObject<UMetaHumanInstance>(Package, TEXT("Instance"), RF_Public | RF_Standalone | RF_Transactional);
	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	ON_SCOPE_EXIT
	{
		Subsystem->ReleaseCollectionSession(Collection, true);
		Subsystem->ReleaseInstanceSession(Instance, true);
	};

	for (const bool bCloseExplicitly : { true, false })
	{
		TStrongObjectPtr<UMetaHumanCollectionSessionHandle> CollectionHandle(Subsystem->OpenCollectionSession(Collection, TEXT("PythonLifetime")));
		TStrongObjectPtr<UMetaHumanInstanceSessionHandle> InstanceHandle(Subsystem->OpenInstanceSession(Instance, TEXT("PythonLifetime")));
		TestTrue(TEXT("Python lifetime handles open"), CollectionHandle.IsValid() && InstanceHandle.IsValid());
		const FString CollectionHandlePath = CollectionHandle->GetPathName();
		const FString InstanceHandlePath = InstanceHandle->GetPathName();
		const TCHAR* CloseReason = bCloseExplicitly ? TEXT("it was closed by its client") : TEXT("the session's edits were discarded");
		if (bCloseExplicitly)
		{
			CollectionHandle->Close();
			InstanceHandle->Close();
		}
		else
		{
			TestTrue(TEXT("Collection Discard closes the script handle"), CollectionHandle->TryDiscardChanges().HasValue());
			TestTrue(TEXT("Instance Discard closes the script handle"), InstanceHandle->TryDiscardChanges().HasValue());
		}
		TestFalse(TEXT("Closed Collection handle no longer retains a session"), CollectionHandle->IsOpen());
		TestFalse(TEXT("Closed Instance handle no longer retains a session"), InstanceHandle->IsOpen());
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const FString Script = FString::Printf(TEXT(
			"expect_error(unreal.find_object(None, '%s').get_staged_collection, \"%s\")\n"
			"expect_error(unreal.find_object(None, '%s').get_staged_instance, \"%s\")\n"),
			*CollectionHandlePath, CloseReason, *InstanceHandlePath, CloseReason);
		if (!TestTrue(TEXT("Python reports the original close reason after garbage collection"), RunTestPython(*this, TEXT("Closed Python handles preserve their reason"), Script)))
		{
			return false;
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
