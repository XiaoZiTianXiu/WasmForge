// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetDefinition.h"
#include "Diff/SUAFDiff.h"
#include "DiffUtils.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Factories/Factory.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "GenericPlatform/GenericApplication.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Layout/Children.h"
#include "Layout/Geometry.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Param/ParamType.h"
#include "UAFAssetDefinitionUtils.h"
#include "UncookedOnlyUtils.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Views/STreeView.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::UAF::Editor::Private::DiffKeyboardShortcutsTest
{
	using FDiffTreeView = STreeView<TSharedPtr<FBlueprintDifferenceTreeEntry>>;

	// SUAFDiff keeps the diff tree private.
	// The test finds the tree by walking the widget hierarchy.
	static TSharedPtr<FDiffTreeView> FindDiffTree(const TSharedRef<SWidget>& InWidget)
	{
		const FString TypeName = InWidget->GetTypeAsString();
		if (TypeName.Contains(TEXT("STreeView")) && TypeName.Contains(TEXT("FBlueprintDifferenceTreeEntry")))
		{
			return StaticCastSharedRef<FDiffTreeView>(InWidget);
		}

		FChildren* Children = InWidget->GetChildren();
		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			if (TSharedPtr<FDiffTreeView> Found = FindDiffTree(Children->GetChildAt(ChildIndex)))
			{
				return Found;
			}
		}
		return nullptr;
	}

	static void FindWidgetsOfType(const TSharedRef<SWidget>& InWidget, const FName InTypeName, TArray<TSharedRef<SWidget>>& OutWidgets)
	{
		if (InWidget->GetType() == InTypeName)
		{
			OutWidgets.Add(InWidget);
		}

		FChildren* Children = InWidget->GetChildren();
		for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
		{
			FindWidgetsOfType(Children->GetChildAt(ChildIndex), InTypeName, OutWidgets);
		}
	}

	static TSharedPtr<SUAFDiff> FindDiffWidget(const TSharedRef<SWidget>& InWidget)
	{
		TArray<TSharedRef<SWidget>> DiffWidgets;
		FindWidgetsOfType(InWidget, "SUAFDiff", DiffWidgets);
		return DiffWidgets.Num() == 1 ? StaticCastSharedRef<SUAFDiff>(DiffWidgets[0]) : TSharedPtr<SUAFDiff>();
	}

	enum class EKeyRepeat : uint8
	{
		No,
		Yes,
	};

	static FKeyEvent MakeKeyEvent(const FInputChord& InChord, const EKeyRepeat InRepeat)
	{
		// FModifierKeysState takes the raw chord fields, because FUICommandList rebuilds the chord from them.
		// The NeedsControl and NeedsCommand helpers swap Control and Command on Mac.
		const FModifierKeysState Modifiers(
			InChord.bShift, false,
			InChord.bCtrl, false,
			InChord.bAlt, false,
			InChord.bCmd, false,
			false);
		return FKeyEvent(InChord.Key, Modifiers, 0, InRepeat == EKeyRepeat::Yes, 0, 0);
	}

	static FInputChord GetActiveChord(const FName InCommandName)
	{
		const TSharedPtr<FUICommandInfo> Command = FInputBindingManager::Get().FindCommandInContext("UAFDiffList", InCommandName);
		if (!Command.IsValid())
		{
			return FInputChord();
		}
		return *Command->GetActiveChord(EMultipleKeyBindingIndex::Primary);
	}

	static TSharedPtr<FBlueprintDifferenceTreeEntry> GetSingleSelection(const TSharedRef<FDiffTreeView>& InTree)
	{
		const TArray<TSharedPtr<FBlueprintDifferenceTreeEntry>> Selected = InTree->GetSelectedItems();
		return Selected.Num() == 1 ? Selected[0] : nullptr;
	}

	// Two added variables guarantee at least two differences to step between when diffed against no asset.
	static TStrongObjectPtr<UUAFRigVMAsset> CreateTestAsset(FAutomationTestBase& InTest)
	{
		UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), UUAFSystemFactory::StaticClass());
		const FName AssetName = MakeUniqueObjectName(GetTransientPackage(), UUAFSystem::StaticClass(), "UAFDiffKeyboardShortcutsTestAsset");
		TStrongObjectPtr<UUAFRigVMAsset> Asset(Cast<UUAFRigVMAsset>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), GetTransientPackage(),
			AssetName, RF_Transient, nullptr, nullptr, NAME_None)));
		if (!InTest.TestTrue(TEXT("Created the test asset"), Asset.IsValid()))
		{
			return nullptr;
		}

		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset.Get());
		if (!InTest.TestNotNull(TEXT("Test asset has editor data"), EditorData))
		{
			return nullptr;
		}

		InTest.TestNotNull(TEXT("Added variable A"), EditorData->AddVariable("A", FAnimNextParamType::GetType<int32>(), TEXT("1"), false, false));
		InTest.TestNotNull(TEXT("Added variable B"), EditorData->AddVariable("B", FAnimNextParamType::GetType<int32>(), TEXT("2"), false, false));
		return Asset;
	}

	struct FShortcutEvents
	{
		FKeyEvent Next;
		FKeyEvent Prev;
	};

	// Builds the key events from the active chords of the commands.
	// The test keeps working if a user remaps the shortcuts.
	// SUAFDiff::Construct registers the UAFDiffList context, so call this after the first SUAFDiff exists.
	static bool MakeShortcutEvents(FAutomationTestBase& InTest, FShortcutEvents& OutEvents)
	{
		const FInputChord NextChord = GetActiveChord("Next");
		const FInputChord PrevChord = GetActiveChord("Previous");
		if (!InTest.TestTrue(TEXT("Next command has a key chord"), NextChord.IsValidChord())
			|| !InTest.TestTrue(TEXT("Previous command has a key chord"), PrevChord.IsValidChord()))
		{
			return false;
		}

		OutEvents.Next = MakeKeyEvent(NextChord, EKeyRepeat::No);
		OutEvents.Prev = MakeKeyEvent(PrevChord, EKeyRepeat::No);
		return true;
	}
}

namespace UE::UAF::Editor
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiffKeyboardShortcutsTest, "Animation.UAF.Editor.Diff.KeyboardShortcuts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDiffKeyboardShortcutsTest::RunTest(const FString& InParameters)
{
	using namespace UE::UAF::Editor::Private::DiffKeyboardShortcutsTest;

	const TStrongObjectPtr<UUAFRigVMAsset> NewAsset = CreateTestAsset(*this);
	if (!NewAsset.IsValid())
	{
		return false;
	}

	const TSharedRef<SUAFDiff> DiffWidget = SNew(SUAFDiff)
		.AssetOld(nullptr)
		.AssetNew(NewAsset.Get())
		.ShowAssetNames(false);

	const TSharedPtr<FDiffTreeView> FoundDiffTree = FindDiffTree(DiffWidget);
	if (!TestTrue(TEXT("Found the diff list tree view"), FoundDiffTree.IsValid()))
	{
		return false;
	}
	const TSharedRef<FDiffTreeView> DiffTree = FoundDiffTree.ToSharedRef();

	FShortcutEvents Events;
	if (!MakeShortcutEvents(*this, Events))
	{
		return false;
	}
	TestFalse(TEXT("Nothing is selected before any shortcut is pressed"), GetSingleSelection(DiffTree).IsValid());

	// Slate bubbles unhandled key events from the focused child up to the diff widget.
	// This direct call stands in for that routing.
	const FGeometry Geometry;
	const FReply FirstNextReply = DiffWidget->OnKeyDown(Geometry, Events.Next);
	TestTrue(TEXT("Next shortcut is handled by the diff widget"), FirstNextReply.IsEventHandled());
	const TSharedPtr<FBlueprintDifferenceTreeEntry> FirstDifference = GetSingleSelection(DiffTree);
	TestTrue(TEXT("Next shortcut selects the first difference"), FirstDifference.IsValid());

	const FReply SecondNextReply = DiffWidget->OnKeyDown(Geometry, Events.Next);
	TestTrue(TEXT("Second Next shortcut is handled by the diff widget"), SecondNextReply.IsEventHandled());
	const TSharedPtr<FBlueprintDifferenceTreeEntry> SecondDifference = GetSingleSelection(DiffTree);
	TestTrue(TEXT("Second Next shortcut selects a difference"), SecondDifference.IsValid());
	TestTrue(TEXT("Second Next shortcut moves to a different difference"), SecondDifference.IsValid() && SecondDifference != FirstDifference);

	const FReply PrevReply = DiffWidget->OnKeyDown(Geometry, Events.Prev);
	TestTrue(TEXT("Previous shortcut is handled by the diff widget"), PrevReply.IsEventHandled());
	const TSharedPtr<FBlueprintDifferenceTreeEntry> PrevDifference = GetSingleSelection(DiffTree);
	TestTrue(TEXT("Previous shortcut returns to the first difference"), FirstDifference.IsValid() && PrevDifference == FirstDifference);

	// Keys without a binding must keep bubbling so the rest of the editor still receives them.
	const FReply UnboundReply = DiffWidget->OnKeyDown(Geometry, FKeyEvent(EKeys::F8, FModifierKeysState(), 0, false, 0, 0));
	TestFalse(TEXT("Unbound keys are not consumed by the diff widget"), UnboundReply.IsEventHandled());

	// Near-miss chords must not run a command, so the selection has to stay on the first difference.
	FInputChord ShiftNextChord = GetActiveChord("Next");
	if (!ShiftNextChord.bShift)
	{
		ShiftNextChord.bShift = true;
		const FReply ShiftNextReply = DiffWidget->OnKeyDown(Geometry, MakeKeyEvent(ShiftNextChord, EKeyRepeat::No));
		TestFalse(TEXT("Next key with an extra Shift is not consumed by the diff widget"), ShiftNextReply.IsEventHandled());
	}

	// The commands are mapped with repeat disabled, so a held key steps only once.
	const FReply RepeatNextReply = DiffWidget->OnKeyDown(Geometry, MakeKeyEvent(GetActiveChord("Next"), EKeyRepeat::Yes));
	TestFalse(TEXT("A repeated Next key event is not consumed by the diff widget"), RepeatNextReply.IsEventHandled());
	TestTrue(TEXT("Near-miss chords leave the selection on the first difference"), FirstDifference.IsValid() && GetSingleSelection(DiffTree) == FirstDifference);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiffKeyboardShortcutsBubbleFromChildrenTest, "Animation.UAF.Editor.Diff.KeyboardShortcutsBubbleFromChildren",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDiffKeyboardShortcutsBubbleFromChildrenTest::RunTest(const FString& InParameters)
{
	using namespace UE::UAF::Editor::Private::DiffKeyboardShortcutsTest;

	const TStrongObjectPtr<UUAFRigVMAsset> NewAsset = CreateTestAsset(*this);
	if (!NewAsset.IsValid())
	{
		return false;
	}

	const TSharedRef<SUAFDiff> DiffWidget = SNew(SUAFDiff)
		.AssetOld(nullptr)
		.AssetNew(NewAsset.Get())
		.ShowAssetNames(false);

	const TSharedPtr<FDiffTreeView> FoundDiffTree = FindDiffTree(DiffWidget);
	if (!TestTrue(TEXT("Found the diff list tree view"), FoundDiffTree.IsValid()))
	{
		return false;
	}
	const TSharedRef<FDiffTreeView> DiffTree = FoundDiffTree.ToSharedRef();

	FShortcutEvents Events;
	if (!MakeShortcutEvents(*this, Events))
	{
		return false;
	}

	const TSharedRef<SWidget> FocusOnOpen = DiffWidget->GetWidgetToFocusOnOpen();
	TestTrue(TEXT("The diff tree gets focus when the window opens"), FocusOnOpen == StaticCastSharedRef<SWidget>(DiffTree));
	TestTrue(TEXT("The widget focused on open supports keyboard focus"), FocusOnOpen->SupportsKeyboardFocus());

	// A child that handled F7 or Ctrl+F7 itself would stop the key from bubbling up to the diff widget.
	const FGeometry Geometry;
	TestFalse(TEXT("The diff tree lets Next bubble"), DiffTree->OnKeyDown(Geometry, Events.Next).IsEventHandled());
	TestFalse(TEXT("The diff tree lets Previous bubble"), DiffTree->OnKeyDown(Geometry, Events.Prev).IsEventHandled());

	TestTrue(TEXT("Next shortcut is handled by the diff widget"), DiffWidget->OnKeyDown(Geometry, Events.Next).IsEventHandled());

	TArray<TSharedRef<SWidget>> GraphWidgets;
	FindWidgetsOfType(DiffWidget, "SGraphEditorImpl", GraphWidgets);
	FindWidgetsOfType(DiffWidget, "SGraphPanel", GraphWidgets);
	TestTrue(TEXT("Found the graph editor widgets"), GraphWidgets.Num() > 0);
	for (const TSharedRef<SWidget>& GraphWidget : GraphWidgets)
	{
		const FString TypeName = GraphWidget->GetTypeAsString();
		TestFalse(FString::Printf(TEXT("%s lets Next bubble"), *TypeName), GraphWidget->OnKeyDown(Geometry, Events.Next).IsEventHandled());
		TestFalse(FString::Printf(TEXT("%s lets Previous bubble"), *TypeName), GraphWidget->OnKeyDown(Geometry, Events.Prev).IsEventHandled());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiffKeyboardShortcutsWorkWhenWindowOpensTest, "Animation.UAF.Editor.Diff.KeyboardShortcutsWorkWhenWindowOpens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDiffKeyboardShortcutsWorkWhenWindowOpensTest::RunTest(const FString& InParameters)
{
	using namespace UE::UAF::Editor::Private::DiffKeyboardShortcutsTest;

	const TStrongObjectPtr<UUAFRigVMAsset> NewAsset = CreateTestAsset(*this);
	if (!NewAsset.IsValid())
	{
		return false;
	}

	FSlateApplication& SlateApp = FSlateApplication::Get();
	const TArray<TSharedRef<SWindow>> WindowsBefore = SlateApp.GetTopLevelWindows();

	FAssetDiffArgs DiffArgs;
	DiffArgs.NewAsset = NewAsset.Get();
	if (!TestTrue(TEXT("The diff command opens a window"), PerformUAFAssetDiff(DiffArgs, INVTEXT("UAF System")) == EAssetCommandResult::Handled))
	{
		return false;
	}

	TSharedPtr<SWindow> DiffWindow;
	for (const TSharedRef<SWindow>& Window : SlateApp.GetTopLevelWindows())
	{
		if (!WindowsBefore.Contains(Window) && FindDiffWidget(Window).IsValid())
		{
			DiffWindow = Window;
			break;
		}
	}
	if (!TestTrue(TEXT("Found the diff window"), DiffWindow.IsValid()))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		SlateApp.DestroyWindowImmediately(DiffWindow.ToSharedRef());
	};

	const TSharedPtr<FDiffTreeView> FoundDiffTree = FindDiffTree(DiffWindow.ToSharedRef());
	if (!TestTrue(TEXT("Found the diff list tree view"), FoundDiffTree.IsValid()))
	{
		return false;
	}
	const TSharedRef<FDiffTreeView> DiffTree = FoundDiffTree.ToSharedRef();

	FShortcutEvents Events;
	if (!MakeShortcutEvents(*this, Events))
	{
		return false;
	}

	// The platform sends the activate event when the window first shows.
	// The test sends it directly, so the run does not depend on the window manager.
	SlateApp.ProcessWindowActivatedEvent(FWindowActivateEvent(FWindowActivateEvent::EA_Activate, DiffWindow.ToSharedRef()));
	const TSharedPtr<SWidget> FocusedWidget = SlateApp.GetKeyboardFocusedWidget();
	TestTrue(FString::Printf(TEXT("The diff tree has keyboard focus after the window opens (focused: %s)"), FocusedWidget.IsValid() ? *FocusedWidget->GetTypeAsString() : TEXT("nothing")),
		FocusedWidget == StaticCastSharedRef<SWidget>(DiffTree));

	SlateApp.ProcessKeyDownEvent(Events.Next);
	const TSharedPtr<FBlueprintDifferenceTreeEntry> FirstDifference = GetSingleSelection(DiffTree);
	TestTrue(TEXT("Next shortcut selects a difference right after the window opens"), FirstDifference.IsValid());

	SlateApp.ProcessKeyDownEvent(Events.Next);
	const TSharedPtr<FBlueprintDifferenceTreeEntry> SecondDifference = GetSingleSelection(DiffTree);
	TestTrue(TEXT("Second Next shortcut moves to a different difference"), SecondDifference.IsValid() && SecondDifference != FirstDifference);

	SlateApp.ProcessKeyDownEvent(Events.Prev);
	TestTrue(TEXT("Previous shortcut returns to the first difference"), FirstDifference.IsValid() && GetSingleSelection(DiffTree) == FirstDifference);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiffKeyboardShortcutsNoDifferencesTest, "Animation.UAF.Editor.Diff.KeyboardShortcutsNoDifferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDiffKeyboardShortcutsNoDifferencesTest::RunTest(const FString& InParameters)
{
	using namespace UE::UAF::Editor::Private::DiffKeyboardShortcutsTest;

	const TStrongObjectPtr<UUAFRigVMAsset> Asset = CreateTestAsset(*this);
	if (!Asset.IsValid())
	{
		return false;
	}

	const TSharedRef<SUAFDiff> DiffWidget = SNew(SUAFDiff)
		.AssetOld(Asset.Get())
		.AssetNew(Asset.Get())
		.ShowAssetNames(false);

	const TSharedPtr<FDiffTreeView> FoundDiffTree = FindDiffTree(DiffWidget);
	if (!TestTrue(TEXT("Found the diff list tree view"), FoundDiffTree.IsValid()))
	{
		return false;
	}
	const TSharedRef<FDiffTreeView> DiffTree = FoundDiffTree.ToSharedRef();

	FShortcutEvents Events;
	if (!MakeShortcutEvents(*this, Events))
	{
		return false;
	}

	// The shortcuts behave like the toolbar buttons: handled, but there is nothing to step to.
	const FGeometry Geometry;
	TestTrue(TEXT("Next shortcut is handled without differences"), DiffWidget->OnKeyDown(Geometry, Events.Next).IsEventHandled());
	TestTrue(TEXT("Next shortcut selects nothing without differences"), DiffTree->GetSelectedItems().IsEmpty());
	TestTrue(TEXT("Previous shortcut is handled without differences"), DiffWidget->OnKeyDown(Geometry, Events.Prev).IsEventHandled());
	TestTrue(TEXT("Previous shortcut selects nothing without differences"), DiffTree->GetSelectedItems().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDiffKeyboardShortcutsClampAtEndsTest, "Animation.UAF.Editor.Diff.KeyboardShortcutsClampAtEnds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDiffKeyboardShortcutsClampAtEndsTest::RunTest(const FString& InParameters)
{
	using namespace UE::UAF::Editor::Private::DiffKeyboardShortcutsTest;

	const TStrongObjectPtr<UUAFRigVMAsset> NewAsset = CreateTestAsset(*this);
	if (!NewAsset.IsValid())
	{
		return false;
	}

	const TSharedRef<SUAFDiff> DiffWidget = SNew(SUAFDiff)
		.AssetOld(nullptr)
		.AssetNew(NewAsset.Get())
		.ShowAssetNames(false);

	const TSharedPtr<FDiffTreeView> FoundDiffTree = FindDiffTree(DiffWidget);
	if (!TestTrue(TEXT("Found the diff list tree view"), FoundDiffTree.IsValid()))
	{
		return false;
	}
	const TSharedRef<FDiffTreeView> DiffTree = FoundDiffTree.ToSharedRef();

	FShortcutEvents Events;
	if (!MakeShortcutEvents(*this, Events))
	{
		return false;
	}

	const FGeometry Geometry;
	TestTrue(TEXT("Previous shortcut is handled with nothing selected"), DiffWidget->OnKeyDown(Geometry, Events.Prev).IsEventHandled());
	TestTrue(TEXT("Previous shortcut with nothing selected is a no-op"), DiffTree->GetSelectedItems().IsEmpty());

	DiffWidget->OnKeyDown(Geometry, Events.Next);
	const TSharedPtr<FBlueprintDifferenceTreeEntry> FirstDifference = GetSingleSelection(DiffTree);
	if (!TestTrue(TEXT("Next shortcut selects the first difference"), FirstDifference.IsValid()))
	{
		return false;
	}
	DiffWidget->OnKeyDown(Geometry, Events.Prev);
	TestTrue(TEXT("Previous shortcut at the first difference keeps the selection"), GetSingleSelection(DiffTree) == FirstDifference);

	// Step forward until the selection stops moving. Clamping stops it at the last difference; wrapping would never stop.
	constexpr int32 MaxSteps = 1000;
	TSharedPtr<FBlueprintDifferenceTreeEntry> LastDifference = FirstDifference;
	bool bReachedLastDifference = false;
	for (int32 Step = 0; Step < MaxSteps && !bReachedLastDifference; ++Step)
	{
		DiffWidget->OnKeyDown(Geometry, Events.Next);
		const TSharedPtr<FBlueprintDifferenceTreeEntry> Selected = GetSingleSelection(DiffTree);
		bReachedLastDifference = Selected == LastDifference;
		LastDifference = Selected;
	}
	TestTrue(TEXT("Next shortcut stops at the last difference"), bReachedLastDifference);
	TestTrue(TEXT("Next shortcut at the last difference keeps a selection"), LastDifference.IsValid());
	TestTrue(TEXT("The last difference is not the first one"), LastDifference != FirstDifference);

	DiffWidget->OnKeyDown(Geometry, Events.Prev);
	const TSharedPtr<FBlueprintDifferenceTreeEntry> BeforeLastDifference = GetSingleSelection(DiffTree);
	TestTrue(TEXT("Previous shortcut steps back from the last difference"), BeforeLastDifference.IsValid() && BeforeLastDifference != LastDifference);

	return true;
}

}

#endif // WITH_DEV_AUTOMATION_TESTS
