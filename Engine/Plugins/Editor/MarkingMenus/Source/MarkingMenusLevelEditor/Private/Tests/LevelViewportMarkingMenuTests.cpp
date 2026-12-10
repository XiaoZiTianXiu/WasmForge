// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Bookmarks/IBookmarkTypeTools.h"
#include "Camera/CameraActor.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "EditorInteractiveGizmoManager.h"
#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "GameFramework/WorldSettings.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "ILevelEditor.h"
#include "IMarkingMenusModule.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/ArrangedWidget.h"
#include "Layout/WidgetPath.h"
#include "LevelEditor.h"
#include "LevelEditorMenuContext.h"
#include "LevelEditorViewport.h"
#include "LevelViewportMarkingMenuProvider.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenusLevelEditorCommands.h"
#include "MarkingMenusLevelEditorContext.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenusLevelEditorSettings.h"
#include "MarkingMenuTypes.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "UnrealWidgetFwd.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SWidget.h"

namespace UE::MarkingMenus::LevelEditor::Tests::ViewportProvider
{
	/**
	 * The first level viewport that is on screen, with the widget path to it.
	 * False when there is no Level Editor UI to test against, as in some headless runs.
	 */
	static bool FindOnScreenLevelViewport(TSharedPtr<SLevelViewport>& OutViewport, FWidgetPath& OutPath)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}

		const FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
		if (LevelEditorModule == nullptr)
		{
			return false;
		}

		const TSharedPtr<ILevelEditor> FirstLevelEditor = LevelEditorModule->GetFirstLevelEditor();
		if (!FirstLevelEditor.IsValid())
		{
			return false;
		}

		for (const TSharedPtr<SLevelViewport>& Viewport : FirstLevelEditor->GetViewports())
		{
			FWidgetPath Path;
			if (Viewport.IsValid() && FSlateApplication::Get().FindPathToWidget(Viewport.ToSharedRef(), Path))
			{
				OutViewport = Viewport;
				OutPath = MoveTemp(Path);
				return true;
			}
		}
		return false;
	}

	struct FExpectedSlot
	{
		EMarkingMenuSlot Slot;
		const TCHAR* EntryName;
	};

	/** Expects each listed slot to hold the named entry, either a submenu or one with a bound action. */
	static void ViewportProviderTest_ExpectSlots(FAutomationTestBase& Test, const FMarkingMenuLayout& Layout, TConstArrayView<FExpectedSlot> ExpectedSlots)
	{
		for (const FExpectedSlot& Expected : ExpectedSlots)
		{
			const TCHAR* SlotName = ::LexToString(Expected.Slot);
			const FMarkingMenuItem* Item = Layout.GetSlotItem(Expected.Slot);
			if (Item == nullptr)
			{
				Test.AddError(FString::Printf(TEXT("%ls is empty; expected %ls."), SlotName, Expected.EntryName));
				continue;
			}

			Test.TestEqual(*FString::Printf(TEXT("%ls entry"), SlotName), Item->EntryName, FName(Expected.EntryName));
			Test.TestTrue(*FString::Printf(TEXT("%ls is a submenu or its action is bound"), SlotName), Item->bIsSubMenu || Item->Action.ExecuteAction.IsBound());
		}
	}

	/** Expects each listed slot to hold an item with a bound action, which rules out submenus. */
	static void ViewportProviderTest_ExpectBoundActions(FAutomationTestBase& Test, const FMarkingMenuLayout& Layout, TConstArrayView<FExpectedSlot> ExpectedSlots)
	{
		for (const FExpectedSlot& Expected : ExpectedSlots)
		{
			if (const FMarkingMenuItem* Item = Layout.GetSlotItem(Expected.Slot))
			{
				Test.TestTrue(*FString::Printf(TEXT("%ls action is bound"), ::LexToString(Expected.Slot)), Item->Action.ExecuteAction.IsBound());
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorNavigationMenuResolvesTest, "Editor.MarkingMenus.LevelEditor.NavigationMenuResolves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorNavigationMenuResolvesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor;
	using namespace UE::MarkingMenus::LevelEditor::Tests::ViewportProvider;

	TSharedPtr<SLevelViewport> Viewport;
	FMarkingMenuInvocation Invocation;
	if (!FindOnScreenLevelViewport(Viewport, Invocation.WidgetPath))
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	UMarkingMenusLevelEditorSettings* Settings = GetMutableDefault<UMarkingMenusLevelEditorSettings>();
	const bool bSavedEnableInAllModes = Settings->bEnableInAllModes;
	const TArray<FName> SavedEnabledInEditorModes = Settings->EnabledInEditorModes;
	ON_SCOPE_EXIT
	{
		Settings->bEnableInAllModes = bSavedEnableInAllModes;
		Settings->EnabledInEditorModes = SavedEnabledInEditorModes;
	};
	Settings->bEnableInAllModes = true;

	FLevelViewportMarkingMenuProvider Provider;
	FToolMenuContext MenuContext;
	Provider.PopulateContext(Invocation, MenuContext);

	UToolMenu* GeneratedMenu = UToolMenus::Get()->GenerateMenu(NavigationMenuName, MenuContext);
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu);

	static const FExpectedSlot ExpectedSlots[] =
	{
		{ EMarkingMenuSlot::SE, TEXT("FocusViewportToSelection") },
	};
	ViewportProviderTest_ExpectSlots(*this, Layout, ExpectedSlots);
	ViewportProviderTest_ExpectBoundActions(*this, Layout, ExpectedSlots);

	// Animation Marking Menus fills N, NW, NE, W, E and SW, and Overflow, while Animation mode is active. This test doesn't control the mode, so those are checked by that plugin's own tests.
	TestNull(TEXT("S is empty"), Layout.GetSlotItem(EMarkingMenuSlot::S));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorCamerasMenuResolvesTest, "Editor.MarkingMenus.LevelEditor.CamerasMenuResolves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorCamerasMenuResolvesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor;
	using namespace UE::MarkingMenus::LevelEditor::Tests::ViewportProvider;

	TSharedPtr<SLevelViewport> Viewport;
	FMarkingMenuInvocation Invocation;
	if (!FindOnScreenLevelViewport(Viewport, Invocation.WidgetPath))
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	UMarkingMenusLevelEditorSettings* Settings = GetMutableDefault<UMarkingMenusLevelEditorSettings>();
	const bool bSavedEnableInAllModes = Settings->bEnableInAllModes;
	const TArray<FName> SavedEnabledInEditorModes = Settings->EnabledInEditorModes;
	ON_SCOPE_EXIT
	{
		Settings->bEnableInAllModes = bSavedEnableInAllModes;
		Settings->EnabledInEditorModes = SavedEnabledInEditorModes;
	};
	Settings->bEnableInAllModes = true;

	FLevelViewportMarkingMenuProvider Provider;
	FToolMenuContext MenuContext;
	Provider.PopulateContext(Invocation, MenuContext);

	UToolMenu* GeneratedMenu = UToolMenus::Get()->GenerateMenu(CamerasMenuName, MenuContext);
	if (GeneratedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null."));
		return false;
	}

	const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu);

	static const FExpectedSlot ExpectedSlots[] =
	{
		{ EMarkingMenuSlot::NW, TEXT("Perspective") },
		{ EMarkingMenuSlot::N, TEXT("Front") },
		{ EMarkingMenuSlot::NE, TEXT("Top") },
		{ EMarkingMenuSlot::W, TEXT("Left") },
		{ EMarkingMenuSlot::E, TEXT("Right") },
		{ EMarkingMenuSlot::S, TEXT("Back") },
		{ EMarkingMenuSlot::SE, TEXT("Bottom") },
	};
	ViewportProviderTest_ExpectSlots(*this, Layout, ExpectedSlots);
	ViewportProviderTest_ExpectBoundActions(*this, Layout, ExpectedSlots);

	// SW is the Bookmarks submenu unless a module has bound the sequence-entry hook, as MarkingMenusSequencer does.
	const FMarkingMenuItem* SouthWest = Layout.GetSlotItem(EMarkingMenuSlot::SW);
	if (SouthWest == nullptr)
	{
		AddError(TEXT("SW is empty; expected Bookmarks or CameraCuts."));
	}
	else if (SouthWest->EntryName == FName("Bookmarks"))
	{
		TestTrue(TEXT("SW Bookmarks is a submenu"), SouthWest->bIsSubMenu);

		// Enabled exactly when one of the mapped bookmarks is set, computed here from the engine API.
		const FLevelEditorViewportClient& Client = Viewport->GetLevelViewportClient();
		const IBookmarkTypeTools& BookmarkTools = IBookmarkTypeTools::Get();
		const int32 NumberOfMappedBookmarks = FMath::Min<int32>(AWorldSettings::NumMappedBookmarks, static_cast<int32>(BookmarkTools.GetMaxNumberOfBookmarks(&Client)));
		bool bAnyBookmarkSet = false;
		for (int32 BookmarkIndex = 0; BookmarkIndex < NumberOfMappedBookmarks && !bAnyBookmarkSet; ++BookmarkIndex)
		{
			bAnyBookmarkSet = BookmarkTools.CheckBookmark(static_cast<uint32>(BookmarkIndex), &Client);
		}
		TestEqual(TEXT("SW Bookmarks is enabled when any mapped bookmark is set"), SouthWest->IsEnabled(), bAnyBookmarkSet);
	}
	else
	{
		TestEqual(TEXT("SW entry when the sequence hook is bound"), SouthWest->EntryName, FName("CameraCuts"));
	}

	int32 CameraCount = 0;
	if (UWorld* World = Viewport->GetWorld())
	{
		for (TActorIterator<ACameraActor> It(World); It; ++It)
		{
			++CameraCount;
		}
	}
	TestEqual(TEXT("Overflow holds one entry per camera"), Layout.Overflow.Num(), CameraCount);
	for (const FMarkingMenuItem& Item : Layout.Overflow)
	{
		TestTrue(*FString::Printf(TEXT("Overflow item %ls action is bound"), *Item.EntryName.ToString()), Item.Action.ExecuteAction.IsBound());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorTransformMenusResolveTest, "Editor.MarkingMenus.LevelEditor.TransformMenusResolve", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorTransformMenusResolveTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor;
	using namespace UE::MarkingMenus::LevelEditor::Tests::ViewportProvider;

	TSharedPtr<SLevelViewport> Viewport;
	FMarkingMenuInvocation Invocation;
	if (!FindOnScreenLevelViewport(Viewport, Invocation.WidgetPath))
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	UMarkingMenusLevelEditorSettings* Settings = GetMutableDefault<UMarkingMenusLevelEditorSettings>();
	const bool bSavedEnableInAllModes = Settings->bEnableInAllModes;
	const TArray<FName> SavedEnabledInEditorModes = Settings->EnabledInEditorModes;
	ON_SCOPE_EXIT
	{
		Settings->bEnableInAllModes = bSavedEnableInAllModes;
		Settings->EnabledInEditorModes = SavedEnabledInEditorModes;
	};
	Settings->bEnableInAllModes = true;

	FLevelViewportMarkingMenuProvider Provider;
	FToolMenuContext MenuContext;
	Provider.PopulateContext(Invocation, MenuContext);

	const TSharedPtr<FEditorViewportClient> ViewportClient = Viewport->GetViewportClient();
	if (!ViewportClient.IsValid())
	{
		AddError(TEXT("The level viewport has no viewport client."));
		return false;
	}
	const ECoordSystem CoordSystem = ViewportClient->GetWidgetCoordSystemSpace();

	// The same gating as the viewport toolbar's coordinate space menu.
	const bool bGizmosAllowed = UEditorInteractiveGizmoManager::AreEditorGizmosAllowed(Viewport->GetLevelViewportClient().GetModeTools());
	const bool bExplicitAllowed = bGizmosAllowed && UEditorInteractiveGizmoManager::IsExplicitModeEnabled();

	struct FTransformMenuCase
	{
		FName MenuName;
		const TCHAR* SnapEntryName;
		bool bHasCoordinateSpaces;
	};
	const FTransformMenuCase MenuCases[] =
	{
		{ TranslateMenuName.Resolve(), TEXT("LocationGridSnap"), true },
		{ RotateMenuName.Resolve(), TEXT("RotationGridSnap"), true },
		// Scale mode always reports Local, so its menu carries no coordinate spaces.
		{ ScaleMenuName.Resolve(), TEXT("ScaleGridSnap"), false },
	};

	for (const FTransformMenuCase& MenuCase : MenuCases)
	{
		const FString MenuLabel = MenuCase.MenuName.ToString();

		UToolMenu* GeneratedMenu = UToolMenus::Get()->GenerateMenu(MenuCase.MenuName, MenuContext);
		if (GeneratedMenu == nullptr)
		{
			AddError(FString::Printf(TEXT("GenerateMenu returned null for %ls."), *MenuLabel));
			continue;
		}

		const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu);

		if (TestEqual(*FString::Printf(TEXT("%ls overflow count"), *MenuLabel), Layout.Overflow.Num(), 1))
		{
			TestEqual(*FString::Printf(TEXT("%ls overflow entry"), *MenuLabel), Layout.Overflow[0].EntryName, FName(MenuCase.SnapEntryName));
			TestTrue(*FString::Printf(TEXT("%ls overflow action is bound"), *MenuLabel), Layout.Overflow[0].Action.ExecuteAction.IsBound());
		}

		// Only N, W, NE and E may hold anything, and only on the menus with coordinate spaces.
		TestNull(*FString::Printf(TEXT("%ls: NW is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::NW));
		TestNull(*FString::Printf(TEXT("%ls: SW is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::SW));
		TestNull(*FString::Printf(TEXT("%ls: S is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::S));
		TestNull(*FString::Printf(TEXT("%ls: SE is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::SE));

		if (!MenuCase.bHasCoordinateSpaces)
		{
			TestNull(*FString::Printf(TEXT("%ls: N is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::N));
			TestNull(*FString::Printf(TEXT("%ls: W is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::W));
			TestNull(*FString::Printf(TEXT("%ls: NE is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::NE));
			TestNull(*FString::Printf(TEXT("%ls: E is empty"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::E));
			continue;
		}

		const FExpectedSlot StaticSpaceSlots[] =
		{
			{ EMarkingMenuSlot::N, TEXT("RelativeCoordinateSystem_Local") },
			{ EMarkingMenuSlot::W, TEXT("RelativeCoordinateSystem_World") },
		};
		ViewportProviderTest_ExpectSlots(*this, Layout, StaticSpaceSlots);

		const FMarkingMenuItem* LocalItem = Layout.GetSlotItem(EMarkingMenuSlot::N);
		const FMarkingMenuItem* WorldItem = Layout.GetSlotItem(EMarkingMenuSlot::W);
		if (LocalItem != nullptr && WorldItem != nullptr)
		{
			TestEqual(*FString::Printf(TEXT("%ls: Local checked state matches the viewport"), *MenuLabel), LocalItem->IsChecked(), CoordSystem == COORD_Local);
			TestEqual(*FString::Printf(TEXT("%ls: World checked state matches the viewport"), *MenuLabel), WorldItem->IsChecked(), CoordSystem == COORD_World);
		}

		if (bGizmosAllowed)
		{
			const FExpectedSlot ParentSlot[] = { { EMarkingMenuSlot::NE, TEXT("RelativeCoordinateSystem_Parent") } };
			ViewportProviderTest_ExpectSlots(*this, Layout, ParentSlot);
		}
		else
		{
			TestNull(*FString::Printf(TEXT("%ls: NE is empty without editor gizmos"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::NE));
		}

		if (bExplicitAllowed)
		{
			const FExpectedSlot ExplicitSlot[] = { { EMarkingMenuSlot::E, TEXT("RelativeCoordinateSystem_Explicit") } };
			ViewportProviderTest_ExpectSlots(*this, Layout, ExplicitSlot);
		}
		else
		{
			TestNull(*FString::Printf(TEXT("%ls: E is empty without Explicit mode"), *MenuLabel), Layout.GetSlotItem(EMarkingMenuSlot::E));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorProviderModeGatingTest, "Editor.MarkingMenus.LevelEditor.ProviderModeGating", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorProviderModeGatingTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor::Tests::ViewportProvider;

	TSharedPtr<SLevelViewport> Viewport;
	FMarkingMenuInvocation Invocation;
	if (!FindOnScreenLevelViewport(Viewport, Invocation.WidgetPath))
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	UMarkingMenusLevelEditorSettings* Settings = GetMutableDefault<UMarkingMenusLevelEditorSettings>();
	const bool bSavedEnableInAllModes = Settings->bEnableInAllModes;
	const TArray<FName> SavedEnabledInEditorModes = Settings->EnabledInEditorModes;
	ON_SCOPE_EXIT
	{
		Settings->bEnableInAllModes = bSavedEnableInAllModes;
		Settings->EnabledInEditorModes = SavedEnabledInEditorModes;
	};

	FLevelViewportMarkingMenuProvider Provider;

	Settings->bEnableInAllModes = true;
	const int32 EnabledMatchIndex = Provider.Match(Invocation);
	const bool bIsPathIndex = EnabledMatchIndex >= 0 && EnabledMatchIndex < Invocation.WidgetPath.Widgets.Num();
	if (TestTrue(TEXT("Enabled in all modes: Match returns a widget path index"), bIsPathIndex))
	{
		const SWidget* MatchedWidget = &Invocation.WidgetPath.Widgets[EnabledMatchIndex].Widget.Get();
		TestTrue(TEXT("Enabled in all modes: the matched widget is the viewport"), MatchedWidget == Viewport.Get());
	}

	Settings->bEnableInAllModes = false;
	Settings->EnabledInEditorModes = { FName("MarkingMenusTest.NoSuchMode") };
	TestEqual(TEXT("Enabled only in an inactive mode: Match returns INDEX_NONE"), Provider.Match(Invocation), INDEX_NONE);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorAvailabilityDescriptionTest, "Editor.MarkingMenus.LevelEditor.AvailabilityDescription", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorAvailabilityDescriptionTest::RunTest(const FString& Parameters)
{
	// NewObject of a config class copies the CDO's saved user config, so every field is set explicitly.
	UMarkingMenusLevelEditorSettings* Settings = NewObject<UMarkingMenusLevelEditorSettings>();
	if (Settings == nullptr)
	{
		AddError(TEXT("NewObject returned null."));
		return false;
	}
	Settings->EnabledInEditorModes.Reset();

	Settings->bEnableInAllModes = true;
	TestEqual(TEXT("All modes"), Settings->GetAvailabilityDescription().ToString(), FString(TEXT("Level viewports, in every editor mode")));

	Settings->bEnableInAllModes = false;
	Settings->EnabledInEditorModes = { FName(TEXT("MarkingMenusTest.NoSuchMode")) };
	TestEqual(TEXT("One unknown mode falls back to its ID"), Settings->GetAvailabilityDescription().ToString(), FString(TEXT("Level viewports, in MarkingMenusTest.NoSuchMode mode")));

	Settings->EnabledInEditorModes = { FName(TEXT("MarkingMenusTest.NoSuchModeA")), FName(TEXT("MarkingMenusTest.NoSuchModeB")) };
	TestEqual(TEXT("Several modes are listed in order"), Settings->GetAvailabilityDescription().ToString(), FString(TEXT("Level viewports, in any of these modes: MarkingMenusTest.NoSuchModeA, MarkingMenusTest.NoSuchModeB")));

	Settings->EnabledInEditorModes.Reset();
	TestEqual(TEXT("No modes"), Settings->GetAvailabilityDescription().ToString(), FString(TEXT("Level viewports, in no editor mode")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorPreviewContextUsesActiveViewportTest, "Editor.MarkingMenus.LevelEditor.PreviewContextUsesActiveViewport", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorPreviewContextUsesActiveViewportTest::RunTest(const FString& Parameters)
{
	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
	if (LevelEditorModule == nullptr)
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const TSharedPtr<SLevelViewport> ActiveViewport = LevelEditorModule->GetFirstActiveLevelViewport();

	FLevelViewportMarkingMenuProvider Provider;
	FToolMenuContext MenuContext;
	const bool bPopulated = Provider.PopulatePreviewContext(MenuContext);

	if (!ActiveViewport.IsValid())
	{
		AddInfo(TEXT("No active level viewport: expecting PopulatePreviewContext to return false."));
		TestFalse(TEXT("No active viewport: PopulatePreviewContext returns false"), bPopulated);
		return true;
	}

	AddInfo(TEXT("Active level viewport found: expecting PopulatePreviewContext to return true with that viewport."));
	TestTrue(TEXT("Active viewport: PopulatePreviewContext returns true"), bPopulated);

	const ULevelViewportContext* ViewportContext = MenuContext.FindContext<ULevelViewportContext>();
	TestNotNull(TEXT("The context holds a ULevelViewportContext"), ViewportContext);
	if (ViewportContext == nullptr)
	{
		return false;
	}
	TestTrue(TEXT("The ULevelViewportContext holds the active viewport"), ViewportContext->LevelViewport.Pin() == ActiveViewport);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelEditorSuggestsViewportCommandsTest, "Editor.MarkingMenus.LevelEditor.SuggestsViewportCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLevelEditorSuggestsViewportCommandsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor;

	const FName MenuNames[] = { NavigationMenuName.Resolve(), CamerasMenuName.Resolve(), TranslateMenuName.Resolve(), RotateMenuName.Resolve(), ScaleMenuName.Resolve() };
	for (const FName MenuName : MenuNames)
	{
		const TArray<FName> Contexts = IMarkingMenusModule::Get().GetSuggestedCommandContexts(MenuName);
		TestTrue(*FString::Printf(TEXT("%s suggests EditorViewport"), *MenuName.ToString()), Contexts.Contains(FName("EditorViewport")));
		TestTrue(*FString::Printf(TEXT("%s suggests LevelViewport"), *MenuName.ToString()), Contexts.Contains(FName("LevelViewport")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorContextHookAddsCommandListsTest, "Editor.MarkingMenus.LevelEditor.ContextHookAddsCommandLists", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorContextHookAddsCommandListsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor;

	FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
	if (LevelEditorModule == nullptr || !LevelEditorModule->GetFirstActiveLevelViewport().IsValid() || !FMarkingMenusLevelEditorCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires an active level viewport and the Marking Menus Level Editor commands"));
		return true;
	}

	// Navigation is only a trigger chord, so no command list of the viewport maps it.
	const TSharedPtr<FUICommandInfo> Command = FMarkingMenusLevelEditorCommands::Get().Navigation;
	const TSharedRef<FUICommandList> HookCommands = MakeShared<FUICommandList>();
	HookCommands->MapAction(Command, FExecuteAction::CreateLambda([]() {}));

	FLevelViewportMarkingMenuProvider Provider;
	{
		FToolMenuContext WithoutHook;
		Provider.PopulatePreviewContext(WithoutHook);
		TestNull(TEXT("Without the hook the command is unmapped"), WithoutHook.GetActionForCommand(Command));
	}

	const FDelegateHandle HookHandle = OnPopulateLevelViewportMenuContext().AddLambda([HookCommands](FToolMenuContext& OutContext)
	{
		OutContext.AppendCommandList(HookCommands);
	});
	ON_SCOPE_EXIT
	{
		OnPopulateLevelViewportMenuContext().Remove(HookHandle);
	};

	FToolMenuContext WithHook;
	TestTrue(TEXT("The preview context is filled"), Provider.PopulatePreviewContext(WithHook));
	TestNotNull(TEXT("A command list the hook adds resolves in a level viewport menu"), WithHook.GetActionForCommand(Command));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorCamerasSequenceEntryHookTest, "Editor.MarkingMenus.LevelEditor.CamerasSequenceEntryHook", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorCamerasSequenceEntryHookTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor;
	using namespace UE::MarkingMenus::LevelEditor::Tests::ViewportProvider;

	TSharedPtr<SLevelViewport> Viewport;
	FMarkingMenuInvocation Invocation;
	if (!FindOnScreenLevelViewport(Viewport, Invocation.WidgetPath))
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	UMarkingMenusLevelEditorSettings* Settings = GetMutableDefault<UMarkingMenusLevelEditorSettings>();
	const bool bSavedEnableInAllModes = Settings->bEnableInAllModes;
	const TArray<FName> SavedEnabledInEditorModes = Settings->EnabledInEditorModes;
	// Another module may have bound the hook already, so its binding is kept and put back.
	const FOnAddCamerasSequenceEntry Saved = OnAddCamerasSequenceEntry();
	ON_SCOPE_EXIT
	{
		Settings->bEnableInAllModes = bSavedEnableInAllModes;
		Settings->EnabledInEditorModes = SavedEnabledInEditorModes;
		OnAddCamerasSequenceEntry() = Saved;
	};
	Settings->bEnableInAllModes = true;

	FLevelViewportMarkingMenuProvider Provider;
	FToolMenuContext MenuContext;
	Provider.PopulateContext(Invocation, MenuContext);

	int32 CameraCount = 0;
	if (UWorld* World = Viewport->GetWorld())
	{
		for (TActorIterator<ACameraActor> It(World); It; ++It)
		{
			++CameraCount;
		}
	}

	OnAddCamerasSequenceEntry().BindLambda([](FToolMenuSection& InSection)
	{
		InSection.AddMenuEntry(
			"TestSequenceEntry",
			FText::FromString(TEXT("Test Sequence Entry")),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]() {})));
		return true;
	});

	UToolMenu* BoundMenu = UToolMenus::Get()->GenerateMenu(CamerasMenuName, MenuContext);
	if (BoundMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null with the hook bound."));
		return false;
	}
	const FMarkingMenuLayout BoundLayout = UE::MarkingMenus::ResolveLayout(*BoundMenu);
	static const FExpectedSlot SequenceSlot[] = { { EMarkingMenuSlot::SW, TEXT("TestSequenceEntry") } };
	ViewportProviderTest_ExpectSlots(*this, BoundLayout, SequenceSlot);
	TestEqual(TEXT("Bound hook: Overflow holds only cameras"), BoundLayout.Overflow.Num(), CameraCount);
	for (const FMarkingMenuItem& Item : BoundLayout.Overflow)
	{
		TestNotEqual(TEXT("Bound hook: the sequence entry is not in Overflow"), Item.EntryName, FName("TestSequenceEntry"));
	}

	OnAddCamerasSequenceEntry().BindLambda([](FToolMenuSection&)
	{
		return false;
	});

	UToolMenu* DeclinedMenu = UToolMenus::Get()->GenerateMenu(CamerasMenuName, MenuContext);
	if (DeclinedMenu == nullptr)
	{
		AddError(TEXT("GenerateMenu returned null with the hook declining."));
		return false;
	}
	const FMarkingMenuLayout DeclinedLayout = UE::MarkingMenus::ResolveLayout(*DeclinedMenu);
	const FMarkingMenuItem* SouthWest = DeclinedLayout.GetSlotItem(EMarkingMenuSlot::SW);
	if (SouthWest == nullptr)
	{
		AddError(TEXT("Declining hook: SW is empty; expected Bookmarks."));
	}
	else
	{
		TestEqual(TEXT("Declining hook: SW entry"), SouthWest->EntryName, FName("Bookmarks"));
		TestTrue(TEXT("Declining hook: SW is a submenu"), SouthWest->bIsSubMenu);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusLevelEditorSpaceTriggersTest, "Editor.MarkingMenus.LevelEditor.SpaceTriggers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusLevelEditorSpaceTriggersTest::RunTest(const FString& Parameters)
{
	using namespace UE::MarkingMenus::LevelEditor;

	if (!IMarkingMenusModule::IsAvailable() || !FMarkingMenusLevelEditorCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires the Marking Menus module and the Level Editor commands"));
		return true;
	}

	const TSharedPtr<FUICommandInfo> NavigationCommand = FMarkingMenusLevelEditorCommands::Get().Navigation;
	if (!TestTrue(TEXT("The Navigation command exists"), NavigationCommand.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("The shared command is labelled for both menus"), NavigationCommand->GetLabel().ToString(), FString(TEXT("Viewport Marking Menus")));

	struct FExpectedTrigger
	{
		FName Name;
		FKey MouseButton;
		const TCHAR* DisplayName;
	};
	const FExpectedTrigger ExpectedTriggers[] =
	{
		{ CamerasTriggerName.Resolve(), EKeys::Invalid, TEXT("Cameras") },
		{ NavigationTriggerName.Resolve(), EKeys::RightMouseButton, TEXT("Animation") },
	};

	const TArray<FMarkingMenuTrigger> Triggers = IMarkingMenusModule::Get().GetTriggers();
	for (const FExpectedTrigger& Expected : ExpectedTriggers)
	{
		const FString TriggerLabel = Expected.Name.ToString();
		const FMarkingMenuTrigger* Found = Triggers.FindByPredicate([&Expected](const FMarkingMenuTrigger& InTrigger)
		{
			return InTrigger.Name == Expected.Name;
		});
		if (Found == nullptr)
		{
			AddError(FString::Printf(TEXT("Trigger %ls is not registered."), *TriggerLabel));
			continue;
		}

		TestTrue(*FString::Printf(TEXT("%ls mouse button"), *TriggerLabel), Found->MouseButton == Expected.MouseButton);
		TestTrue(*FString::Printf(TEXT("%ls shares the Navigation command"), *TriggerLabel), Found->Command.Get() == NavigationCommand.Get());
		TestTrue(*FString::Printf(TEXT("%ls passes a tap through"), *TriggerLabel), Found->TapBehavior == EMarkingMenuTapBehavior::PassThrough);
		TestEqual(*FString::Printf(TEXT("%ls display name"), *TriggerLabel), Found->DisplayName.ToString(), FString(Expected.DisplayName));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
