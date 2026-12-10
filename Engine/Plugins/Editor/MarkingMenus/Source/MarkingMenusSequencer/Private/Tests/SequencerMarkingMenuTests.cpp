// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CurveEditorCommands.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "IMarkingMenuContextProvider.h"
#include "IMarkingMenusModule.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "InputCoreTypes.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/ArrangedWidget.h"
#include "Layout/Geometry.h"
#include "Layout/Visibility.h"
#include "Layout/WidgetPath.h"
#include "LevelSequence.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenusSequencerNames.h"
#include "MarkingMenuTypes.h"
#include "Misc/Attribute.h"
#include "Misc/FrameNumber.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "SequencerCommands.h"
#include "SequencerCurveEditorMarkingMenuProvider.h"
#include "SequencerMarkingMenuProvider.h"
#include "SequencerMarkingMenus.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuEntry.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "TweeningUtilsCommands.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::MarkingMenus::SequencerMenus::Tests::Provider
{
	/** A real sequencer over a transient level sequence, closed when the scope ends. */
	struct FSequencerTestScope
	{
		TStrongObjectPtr<ULevelSequence> LevelSequence;
		TSharedPtr<ISequencer> Sequencer;

		/** bInEditWithinLevelEditor makes IsLevelEditorSequencer() true; it opens no Level Sequence Editor. */
		explicit FSequencerTestScope(bool bInEditWithinLevelEditor = false)
		{
			LevelSequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
			if (!LevelSequence.IsValid())
			{
				return;
			}
			LevelSequence->Initialize();
			if (UMovieScene* MovieScene = LevelSequence->GetMovieScene())
			{
				MovieScene->SetPlaybackRange(FFrameNumber(0), 100);
			}

			FSequencerInitParams InitParams;
			InitParams.RootSequence = LevelSequence.Get();
			InitParams.bEditWithinLevelEditor = bInEditWithinLevelEditor;
			InitParams.ViewParams.UniqueName = TEXT("MarkingMenusSequencerTest");

			TWeakObjectPtr<UWorld> EditorWorld;
			if (GEngine != nullptr)
			{
				for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
				{
					if (WorldContext.WorldType == EWorldType::Editor)
					{
						EditorWorld = WorldContext.World();
						break;
					}
				}
			}
			InitParams.PlaybackContext = TAttribute<UObject*>::CreateLambda([EditorWorld]() -> UObject* { return EditorWorld.Get(); });

			ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
			Sequencer = SequencerModule.CreateSequencer(InitParams);
		}

		~FSequencerTestScope()
		{
			Release();
		}

		FSequencerTestScope(const FSequencerTestScope&) = delete;
		FSequencerTestScope& operator=(const FSequencerTestScope&) = delete;

		/** Closes the sequencer and drops this scope's reference to it. */
		void Release()
		{
			if (Sequencer.IsValid())
			{
				Sequencer->Close();
				Sequencer.Reset();
			}
		}
	};

	struct FExpectedSlot
	{
		EMarkingMenuSlot Slot;
		TSharedPtr<FUICommandInfo> Command;
	};

	/** Expects each listed slot to hold the entry named after its command, with a bound action. */
	static void SequencerProviderTest_ExpectSlots(FAutomationTestBase& Test, const FMarkingMenuLayout& Layout, TConstArrayView<FExpectedSlot> ExpectedSlots)
	{
		for (const FExpectedSlot& Expected : ExpectedSlots)
		{
			const TCHAR* SlotName = ::LexToString(Expected.Slot);
			const FMarkingMenuItem* Item = Layout.GetSlotItem(Expected.Slot);
			if (!Expected.Command.IsValid() || Item == nullptr)
			{
				Test.AddError(FString::Printf(TEXT("%ls is empty or has no command."), SlotName));
				continue;
			}

			Test.TestEqual(*FString::Printf(TEXT("%ls entry"), SlotName), Item->EntryName, Expected.Command->GetCommandName());
			Test.TestTrue(*FString::Printf(TEXT("%ls action is bound"), SlotName), Item->Action.ExecuteAction.IsBound());
		}
	}

	/** Generates the named menu against the provider's preview context for the tracked sequencer. */
	static UToolMenu* SequencerProviderTest_GenerateMenu(FName InMenuName, const TSharedRef<FSequencerMarkingMenuProvider>& InProvider)
	{
		FToolMenuContext MenuContext;
		if (!InProvider->PopulatePreviewContext(MenuContext))
		{
			return nullptr;
		}
		return UToolMenus::Get()->GenerateMenu(InMenuName, MenuContext);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerProviderMatchesOnlySequencerWidgetTest, "Editor.MarkingMenus.Sequencer.ProviderMatchesOnlySequencerWidget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerProviderMatchesOnlySequencerWidgetTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	FSequencerTestScope Scope;
	if (!Scope.Sequencer.IsValid())
	{
		AddError(TEXT("Could not create a sequencer."));
		return false;
	}

	const TArray<TSharedRef<ISequencer>> Sequencers = { Scope.Sequencer.ToSharedRef() };
	const TSharedRef<SWindow> Window = SNew(SWindow);

	{
		FArrangedChildren Children(EVisibility::All);
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(Window, FGeometry()));
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(Scope.Sequencer->GetSequencerWidget(), FGeometry()));
		const FWidgetPath SequencerPath(Window, Children);
		TestEqual(TEXT("Sequencer widget index"), FSequencerMarkingMenuProvider::FindSequencerWidgetIndex(SequencerPath, Sequencers), 1);
	}

	{
		// A widget below the sequencer's still resolves to the sequencer's own index.
		FArrangedChildren Children(EVisibility::All);
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(Window, FGeometry()));
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(Scope.Sequencer->GetSequencerWidget(), FGeometry()));
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(SNew(SBox), FGeometry()));
		const FWidgetPath NestedPath(Window, Children);
		TestEqual(TEXT("Index with a widget below the sequencer"), FSequencerMarkingMenuProvider::FindSequencerWidgetIndex(NestedPath, Sequencers), 1);
	}

	{
		FArrangedChildren Children(EVisibility::All);
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(Window, FGeometry()));
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(SNew(SBox), FGeometry()));
		const FWidgetPath UnrelatedPath(Window, Children);
		TestEqual(TEXT("Unrelated widget index"), FSequencerMarkingMenuProvider::FindSequencerWidgetIndex(UnrelatedPath, Sequencers), static_cast<int32>(INDEX_NONE));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerMenusResolveAgainstLiveSequencerTest, "Editor.MarkingMenus.Sequencer.MenusResolveAgainstLiveSequencer", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerMenusResolveAgainstLiveSequencerTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;
	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	FSequencerTestScope Scope;
	if (!Scope.Sequencer.IsValid())
	{
		AddError(TEXT("Could not create a sequencer."));
		return false;
	}

	const TSharedRef<FSequencerMarkingMenuProvider> Provider = MakeShared<FSequencerMarkingMenuProvider>();
	Provider->TrackSequencer(Scope.Sequencer.ToSharedRef());

	const FSequencerCommands& Commands = FSequencerCommands::Get();

	UToolMenu* MainMenu = SequencerProviderTest_GenerateMenu(MainMenuName.Resolve(), Provider);
	if (MainMenu == nullptr)
	{
		AddError(TEXT("Could not generate the Main menu."));
		return false;
	}

	const FMarkingMenuLayout MainLayout = UE::MarkingMenus::ResolveLayout(*MainMenu);
	const FExpectedSlot MainSlots[] =
	{
		{ EMarkingMenuSlot::N, Commands.SetKey },
		{ EMarkingMenuSlot::NE, Commands.StepToNextKey },
		{ EMarkingMenuSlot::E, Commands.StepForward },
		{ EMarkingMenuSlot::SE, Commands.JumpToEnd },
		{ EMarkingMenuSlot::S, Commands.ZoomToFit },
		{ EMarkingMenuSlot::SW, Commands.JumpToStart },
		{ EMarkingMenuSlot::W, Commands.StepBackward },
		{ EMarkingMenuSlot::NW, Commands.StepToPreviousKey },
	};
	SequencerProviderTest_ExpectSlots(*this, MainLayout, MainSlots);

	const FMarkingMenuItem* NextKeyItem = MainLayout.GetSlotItem(EMarkingMenuSlot::NE);
	if (NextKeyItem != nullptr)
	{
		TestEqual(TEXT("NE label"), NextKeyItem->Label.ToString(), FString(TEXT("Next Key")));
	}
	const FMarkingMenuItem* PreviousKeyItem = MainLayout.GetSlotItem(EMarkingMenuSlot::NW);
	if (PreviousKeyItem != nullptr)
	{
		TestEqual(TEXT("NW label"), PreviousKeyItem->Label.ToString(), FString(TEXT("Previous Key")));
	}

	const TArray<TSharedPtr<FUICommandInfo>> OverflowCommands = { Commands.ToggleShowCurveEditor, Commands.ToggleAutoKeyEnabled, Commands.ToggleIsSnapEnabled };
	TestEqual(TEXT("Main overflow count"), MainLayout.Overflow.Num(), OverflowCommands.Num());
	for (int32 OverflowIndex = 0; OverflowIndex < MainLayout.Overflow.Num() && OverflowIndex < OverflowCommands.Num(); ++OverflowIndex)
	{
		const FMarkingMenuItem& OverflowItem = MainLayout.Overflow[OverflowIndex];
		if (!OverflowCommands[OverflowIndex].IsValid())
		{
			AddError(TEXT("An overflow command is missing."));
			continue;
		}
		TestEqual(*FString::Printf(TEXT("Overflow %d entry"), OverflowIndex), OverflowItem.EntryName, OverflowCommands[OverflowIndex]->GetCommandName());
		TestTrue(*FString::Printf(TEXT("Overflow %d action is bound"), OverflowIndex), OverflowItem.Action.ExecuteAction.IsBound());
	}

	UToolMenu* InterpolationMenu = SequencerProviderTest_GenerateMenu(InterpolationMenuName.Resolve(), Provider);
	if (InterpolationMenu == nullptr)
	{
		AddError(TEXT("Could not generate the Interpolation menu."));
		return false;
	}

	const FMarkingMenuLayout InterpolationLayout = UE::MarkingMenus::ResolveLayout(*InterpolationMenu);
	const FExpectedSlot InterpolationSlots[] =
	{
		{ EMarkingMenuSlot::N, Commands.SetInterpolationCubicSmartAuto },
		{ EMarkingMenuSlot::NE, Commands.SetInterpolationCubicAuto },
		{ EMarkingMenuSlot::E, Commands.SetInterpolationCubicUser },
		{ EMarkingMenuSlot::SE, Commands.SetInterpolationCubicBreak },
		{ EMarkingMenuSlot::S, Commands.SetInterpolationLinear },
		{ EMarkingMenuSlot::SW, Commands.SetInterpolationConstant },
		{ EMarkingMenuSlot::W, Commands.ToggleWeightedTangents },
	};
	SequencerProviderTest_ExpectSlots(*this, InterpolationLayout, InterpolationSlots);
	for (const FExpectedSlot& Expected : InterpolationSlots)
	{
		const FMarkingMenuItem* LabelItem = InterpolationLayout.GetSlotItem(Expected.Slot);
		if (LabelItem != nullptr && Expected.Command.IsValid())
		{
			TestEqual(*FString::Printf(TEXT("%ls label is the Sequencer command's"), ::LexToString(Expected.Slot)), LabelItem->Label.ToString(), Expected.Command->GetLabel().ToString());
		}
	}
	TestNull(TEXT("Interpolation NW is empty"), InterpolationLayout.GetSlotItem(EMarkingMenuSlot::NW));
	TestEqual(TEXT("Interpolation overflow count"), InterpolationLayout.Overflow.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerKeyInterpolationUsesCurveEditorCommandsTest, "Editor.MarkingMenus.Sequencer.KeyInterpolationUsesCurveEditorCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerKeyInterpolationUsesCurveEditorCommandsTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered() || !FCurveEditorCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer and Curve Editor commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;

	const FSequencerCommands& SequencerCommands = FSequencerCommands::Get();
	const FCurveEditorCommands& CurveEditorCommands = FCurveEditorCommands::Get();

	struct FInterpolationSlot
	{
		EMarkingMenuSlot Slot;
		TSharedPtr<FUICommandInfo> SequencerCommand;
		TSharedPtr<FUICommandInfo> CurveEditorCommand;
	};
	const FInterpolationSlot InterpolationSlots[] =
	{
		{ EMarkingMenuSlot::N, SequencerCommands.SetInterpolationCubicSmartAuto, CurveEditorCommands.InterpolationCubicSmartAuto },
		{ EMarkingMenuSlot::NE, SequencerCommands.SetInterpolationCubicAuto, CurveEditorCommands.InterpolationCubicAuto },
		{ EMarkingMenuSlot::E, SequencerCommands.SetInterpolationCubicUser, CurveEditorCommands.InterpolationCubicUser },
		{ EMarkingMenuSlot::SE, SequencerCommands.SetInterpolationCubicBreak, CurveEditorCommands.InterpolationCubicBreak },
		{ EMarkingMenuSlot::S, SequencerCommands.SetInterpolationLinear, CurveEditorCommands.InterpolationLinear },
		{ EMarkingMenuSlot::SW, SequencerCommands.SetInterpolationConstant, CurveEditorCommands.InterpolationConstant },
		{ EMarkingMenuSlot::W, SequencerCommands.ToggleWeightedTangents, CurveEditorCommands.InterpolationToggleWeighted },
	};

	// A stub list stands in for the panel's, and records which slot's Curve Editor command ran.
	const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
	const TSharedRef<TArray<int32>> RanSlots = MakeShared<TArray<int32>>();
	for (int32 SlotIndex = 0; SlotIndex < UE_ARRAY_COUNT(InterpolationSlots); ++SlotIndex)
	{
		CommandList->MapAction(InterpolationSlots[SlotIndex].CurveEditorCommand, FExecuteAction::CreateLambda([RanSlots, SlotIndex]()
		{
			RanSlots->Add(SlotIndex);
		}));
	}

	CommandList->MapAction(CurveEditorCommands.FlattenTangents, FExecuteAction::CreateLambda([]() {}));

	FToolMenuContext Context;
	Context.AppendCommandList(CommandList);

	UToolMenu* InterpolationMenu = UToolMenus::Get()->GenerateMenu(InterpolationMenuName.Resolve(), Context);
	if (InterpolationMenu == nullptr)
	{
		AddError(TEXT("Could not generate the Key Interpolation menu."));
		return false;
	}

	const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*InterpolationMenu);
	for (int32 SlotIndex = 0; SlotIndex < UE_ARRAY_COUNT(InterpolationSlots); ++SlotIndex)
	{
		const FInterpolationSlot& Expected = InterpolationSlots[SlotIndex];
		const TCHAR* SlotName = ::LexToString(Expected.Slot);
		const FMarkingMenuItem* Item = Layout.GetSlotItem(Expected.Slot);
		if (Item == nullptr || !Expected.SequencerCommand.IsValid())
		{
			AddError(FString::Printf(TEXT("%ls is empty or has no command."), SlotName));
			continue;
		}

		TestEqual(*FString::Printf(TEXT("%ls entry is the Sequencer command's name"), SlotName), Item->EntryName, Expected.SequencerCommand->GetCommandName());
		TestEqual(*FString::Printf(TEXT("%ls label is the Sequencer command's"), SlotName), Item->Label.ToString(), Expected.SequencerCommand->GetLabel().ToString());

		RanSlots->Reset();
		if (Item->Action.ExecuteAction.IsBound())
		{
			Item->Action.ExecuteAction.Execute();
		}
		TestEqual(*FString::Printf(TEXT("%ls ran its Curve Editor command once"), SlotName), RanSlots->Num(), 1);
		if (RanSlots->Num() == 1)
		{
			TestEqual(*FString::Printf(TEXT("%ls ran its own Curve Editor command"), SlotName), (*RanSlots)[0], SlotIndex);
		}
	}

	// Flatten is Curve Editor-only; the live-sequencer test keeps NW empty because Sequencer doesn't map it.
	const FMarkingMenuItem* FlattenItem = Layout.GetSlotItem(EMarkingMenuSlot::NW);
	if (FlattenItem != nullptr)
	{
		TestEqual(TEXT("NW entry"), FlattenItem->EntryName, CurveEditorCommands.FlattenTangents.IsValid() ? CurveEditorCommands.FlattenTangents->GetCommandName() : FName());
		TestEqual(TEXT("NW label"), FlattenItem->Label.ToString(), FString(TEXT("Flatten")));
		TestTrue(TEXT("NW action is bound"), FlattenItem->Action.ExecuteAction.IsBound());
	}
	else
	{
		AddError(TEXT("Key Interpolation NW is empty although the Curve Editor maps Flatten."));
	}
	TestEqual(TEXT("Key Interpolation overflow count"), Layout.Overflow.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerTriggersUseTogglePlayChordTest, "Editor.MarkingMenus.Sequencer.TriggersUseTogglePlayChord", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerTriggersUseTogglePlayChordTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;

	const FSequencerCommands& Commands = FSequencerCommands::Get();
	const TArray<FMarkingMenuTrigger> Triggers = IMarkingMenusModule::Get().GetTriggers();

	const FMarkingMenuTrigger* MainTrigger = Triggers.FindByPredicate([](const FMarkingMenuTrigger& InTrigger)
	{
		return InTrigger.Name == MainTriggerName.Resolve();
	});
	TestNotNull(TEXT("Main trigger"), MainTrigger);
	if (MainTrigger != nullptr)
	{
		TestEqual(TEXT("Main provider"), MainTrigger->ProviderName, ProviderName.Resolve());
		TestEqual(TEXT("Main menu"), MainTrigger->MenuName, MainMenuName.Resolve());
		TestTrue(TEXT("Main chord is Toggle Play"), MainTrigger->Command.Get() == Commands.TogglePlay.Get());
		TestTrue(TEXT("Main is key-only"), MainTrigger->MouseButton == EKeys::Invalid);
		TestTrue(TEXT("Main tap passes through"), MainTrigger->TapBehavior == EMarkingMenuTapBehavior::PassThrough);
		TestEqual(TEXT("Main display name"), MainTrigger->DisplayName.ToString(), FString(TEXT("Sequencer")));
	}

	const FMarkingMenuTrigger* InterpolationTrigger = Triggers.FindByPredicate([](const FMarkingMenuTrigger& InTrigger)
	{
		return InTrigger.Name == InterpolationTriggerName.Resolve();
	});
	TestNotNull(TEXT("Interpolation trigger"), InterpolationTrigger);
	if (InterpolationTrigger != nullptr)
	{
		TestEqual(TEXT("Interpolation provider"), InterpolationTrigger->ProviderName, ProviderName.Resolve());
		TestEqual(TEXT("Interpolation menu"), InterpolationTrigger->MenuName, InterpolationMenuName.Resolve());
		TestTrue(TEXT("Interpolation chord is Toggle Play"), InterpolationTrigger->Command.Get() == Commands.TogglePlay.Get());
		TestTrue(TEXT("Interpolation button is the right mouse button"), InterpolationTrigger->MouseButton == EKeys::RightMouseButton);
		TestTrue(TEXT("Interpolation tap passes through"), InterpolationTrigger->TapBehavior == EMarkingMenuTapBehavior::PassThrough);
		TestEqual(TEXT("Interpolation display name"), InterpolationTrigger->DisplayName.ToString(), FString(TEXT("Key Interpolation")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerSuggestsSequencerCommandsTest, "Editor.MarkingMenus.Sequencer.SuggestsSequencerCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerSuggestsSequencerCommandsTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;

	const FName MenuNames[] = { MainMenuName.Resolve(), InterpolationMenuName.Resolve() };
	for (const FName MenuName : MenuNames)
	{
		const TArray<FName> Contexts = IMarkingMenusModule::Get().GetSuggestedCommandContexts(MenuName);
		TestTrue(*FString::Printf(TEXT("%s suggests Sequencer"), *MenuName.ToString()), Contexts.Contains(CommandContextName.Resolve()));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerClosedSequencerIsDroppedTest, "Editor.MarkingMenus.Sequencer.ClosedSequencerIsDropped", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerClosedSequencerIsDroppedTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	const TSharedRef<FSequencerMarkingMenuProvider> Provider = MakeShared<FSequencerMarkingMenuProvider>();
	// Held past Close() so only the provider's close guard, not weak pruning, can drop the sequencer.
	TSharedPtr<ISequencer> KeptAlive;
	{
		FSequencerTestScope Scope;
		if (!Scope.Sequencer.IsValid())
		{
			AddError(TEXT("Could not create a sequencer."));
			return false;
		}

		KeptAlive = Scope.Sequencer;
		Provider->TrackSequencer(Scope.Sequencer.ToSharedRef());
		FToolMenuContext LiveContext;
		TestTrue(TEXT("A live sequencer gives a preview context"), Provider->PopulatePreviewContext(LiveContext));

		Scope.Release();
	}

	FToolMenuContext ClosedContext;
	TestFalse(TEXT("A closed sequencer gives no preview context"), Provider->PopulatePreviewContext(ClosedContext));

	FMarkingMenuInvocation EmptyInvocation;
	TestEqual(TEXT("An empty path matches nothing"), Provider->Match(EmptyInvocation), static_cast<int32>(INDEX_NONE));

	{
		// Non-empty, so a closed sequencer reaching GetSequencerWidget() would check.
		const TSharedRef<SWindow> Window = SNew(SWindow);
		FArrangedChildren Children(EVisibility::All);
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(Window, FGeometry()));
		Children.AddWidget(EVisibility::Visible, FArrangedWidget(SNew(SBox), FGeometry()));
		FMarkingMenuInvocation PathInvocation;
		PathInvocation.WidgetPath = FWidgetPath(Window, Children);
		TestEqual(TEXT("A closed sequencer matches no path"), Provider->Match(PathInvocation), static_cast<int32>(INDEX_NONE));
	}

	KeptAlive.Reset();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerLevelViewportMenusGetSequencerCommandsTest, "Editor.MarkingMenus.Sequencer.LevelViewportMenusGetSequencerCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerLevelViewportMenusGetSequencerCommandsTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	const FSequencerCommands& Commands = FSequencerCommands::Get();

	{
		FSequencerTestScope StandaloneScope;
		if (!StandaloneScope.Sequencer.IsValid())
		{
			AddError(TEXT("Could not create a sequencer."));
			return false;
		}

		const TSharedRef<FSequencerMarkingMenuProvider> Provider = MakeShared<FSequencerMarkingMenuProvider>();
		Provider->TrackSequencer(StandaloneScope.Sequencer.ToSharedRef());
		FToolMenuContext Context;
		Provider->AppendLevelEditorSequencerCommands(Context);
		TestNull(TEXT("A sequencer outside the level editor adds no commands"), Context.GetActionForCommand(Commands.StepToNextKey));
	}

	FSequencerTestScope LevelEditorScope(true);
	if (!LevelEditorScope.Sequencer.IsValid())
	{
		AddError(TEXT("Could not create a level editor sequencer."));
		return false;
	}

	{
		const TSharedRef<FSequencerMarkingMenuProvider> Provider = MakeShared<FSequencerMarkingMenuProvider>();
		Provider->TrackSequencer(LevelEditorScope.Sequencer.ToSharedRef());
		FToolMenuContext Context;
		Provider->AppendLevelEditorSequencerCommands(Context);
		TestNotNull(TEXT("The level editor sequencer adds Step to Next Key"), Context.GetActionForCommand(Commands.StepToNextKey));
		TestNotNull(TEXT("The level editor sequencer adds Step to Previous Key"), Context.GetActionForCommand(Commands.StepToPreviousKey));
	}

	// The module tracks every sequencer ISequencerModule creates, so the real level viewport menus see this one too.
	const TSharedPtr<const IMarkingMenuContextProvider> ViewportProvider = IMarkingMenusModule::Get().FindContextProvider(UE::MarkingMenus::LevelEditor::ProviderName);
	FToolMenuContext ViewportContext;
	if (!ViewportProvider.IsValid() || !ViewportProvider->PopulatePreviewContext(ViewportContext))
	{
		AddWarning(TEXT("Requires an active level viewport for the level viewport menu check"));
		return true;
	}
	TestNotNull(TEXT("A level viewport menu resolves Step to Next Key"), ViewportContext.GetActionForCommand(Commands.StepToNextKey));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerCameraCutsEntryNeedsCameraCutTrackTest, "Editor.MarkingMenus.Sequencer.CameraCutsEntryNeedsCameraCutTrack", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerCameraCutsEntryNeedsCameraCutTrackTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	FSequencerTestScope LevelEditorScope(true);
	if (!LevelEditorScope.Sequencer.IsValid())
	{
		AddError(TEXT("Could not create a level editor sequencer."));
		return false;
	}

	const TSharedRef<FSequencerMarkingMenuProvider> Provider = MakeShared<FSequencerMarkingMenuProvider>();
	Provider->TrackSequencer(LevelEditorScope.Sequencer.ToSharedRef());

	const TStrongObjectPtr<UToolMenu> Menu(NewObject<UToolMenu>());
	if (!Menu.IsValid())
	{
		AddError(TEXT("Could not create a menu."));
		return false;
	}
	FToolMenuSection& Section = Menu->AddSection(TEXT("SW"));

	TestFalse(TEXT("No camera cut track: no entry"), Provider->AddCameraCutsEntry(Section));
	TestEqual(TEXT("No camera cut track: no block"), Section.Blocks.Num(), 0);

	UMovieScene* MovieScene = LevelEditorScope.LevelSequence.IsValid() ? LevelEditorScope.LevelSequence->GetMovieScene() : nullptr;
	if (MovieScene == nullptr)
	{
		AddError(TEXT("The level sequence has no movie scene."));
		return false;
	}
	MovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass());

	// The command registers while a camera cut track editor exists, so a sequencer that made none has nothing to test.
	if (!FInputBindingManager::Get().FindCommandInContext(TEXT("CameraCutTrack"), TEXT("ToggleLockCamera")).IsValid())
	{
		AddWarning(TEXT("Requires the camera cut track's lock camera command, which is not registered"));
		return true;
	}

	TestTrue(TEXT("A camera cut track: the entry is added"), Provider->AddCameraCutsEntry(Section));
	if (Section.Blocks.Num() != 1)
	{
		AddError(FString::Printf(TEXT("Expected one block, found %d."), Section.Blocks.Num()));
		return false;
	}

	const FToolMenuEntry& Block = Section.Blocks[0];
	TestEqual(TEXT("The block's name"), Block.Name, UE::MarkingMenus::SequencerMenus::CamerasCameraCutsEntryName.Resolve());
	TestEqual(TEXT("The block's label"), Block.Label.Get().ToString(), FString(TEXT("Camera Cuts")));
	TestTrue(TEXT("The block is a toggle button"), Block.UserInterfaceActionType == EUserInterfaceActionType::ToggleButton);

	const FUIAction Action = UE::MarkingMenus::ResolveEntryAction(Block, Section.Context);
	TestTrue(TEXT("The entry can execute"), Action.IsBound() && Action.CanExecute());
	TestTrue(TEXT("The entry is unchecked while the viewport is not locked to the camera cuts"), Action.GetCheckState() == ECheckBoxState::Unchecked);

	// A sequencer outside the level editor never offers the entry.
	FSequencerTestScope StandaloneScope;
	if (!StandaloneScope.Sequencer.IsValid() || !StandaloneScope.LevelSequence.IsValid())
	{
		AddError(TEXT("Could not create a standalone sequencer."));
		return false;
	}
	if (UMovieScene* StandaloneMovieScene = StandaloneScope.LevelSequence->GetMovieScene())
	{
		StandaloneMovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass());
	}
	const TSharedRef<FSequencerMarkingMenuProvider> StandaloneProvider = MakeShared<FSequencerMarkingMenuProvider>();
	StandaloneProvider->TrackSequencer(StandaloneScope.Sequencer.ToSharedRef());
	FToolMenuSection& StandaloneSection = Menu->AddSection(TEXT("Standalone"));
	TestFalse(TEXT("A sequencer outside the level editor: no entry"), StandaloneProvider->AddCameraCutsEntry(StandaloneSection));
	TestEqual(TEXT("A sequencer outside the level editor: no block"), StandaloneSection.Blocks.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerCurveEditorPanelIndexIsDeepestMatchTest, "Editor.MarkingMenus.Sequencer.CurveEditorPanelIndexIsDeepestMatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerCurveEditorPanelIndexIsDeepestMatchTest::RunTest(const FString& Parameters)
{
	// A real panel can't be built without a toolkit host, so SBox stand-ins play the Curve Editor panels.
	const TSharedRef<SWindow> Window = SNew(SWindow);
	const TSharedRef<SWidget> OuterBox = SNew(SBox);
	const TSharedRef<SWidget> InnerBox = SNew(SBox);
	const TSharedRef<SWidget> UnrelatedBox = SNew(SBox);

	FArrangedChildren Children(EVisibility::All);
	Children.AddWidget(EVisibility::Visible, FArrangedWidget(Window, FGeometry()));
	Children.AddWidget(EVisibility::Visible, FArrangedWidget(OuterBox, FGeometry()));
	Children.AddWidget(EVisibility::Visible, FArrangedWidget(InnerBox, FGeometry()));
	const FWidgetPath Path(Window, Children);

	const TArray<TSharedRef<SWidget>> InnerOnly = { InnerBox };
	TestEqual(TEXT("A panel at the end of the path"), FSequencerCurveEditorMarkingMenuProvider::FindPanelIndex(Path, InnerOnly), 2);

	const TArray<TSharedRef<SWidget>> OuterAndInner = { OuterBox, InnerBox };
	TestEqual(TEXT("The deepest of two matching panels wins"), FSequencerCurveEditorMarkingMenuProvider::FindPanelIndex(Path, OuterAndInner), 2);

	const TArray<TSharedRef<SWidget>> UnrelatedOnly = { UnrelatedBox };
	TestEqual(TEXT("A panel outside the path"), FSequencerCurveEditorMarkingMenuProvider::FindPanelIndex(Path, UnrelatedOnly), static_cast<int32>(INDEX_NONE));

	const FWidgetPath EmptyPath;
	TestEqual(TEXT("An empty path"), FSequencerCurveEditorMarkingMenuProvider::FindPanelIndex(EmptyPath, InnerOnly), static_cast<int32>(INDEX_NONE));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerCurveEditorProviderIgnoresSequencersWithoutLevelEditorCurveEditorTest, "Editor.MarkingMenus.Sequencer.CurveEditorProviderIgnoresSequencersWithoutLevelEditorCurveEditor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerCurveEditorProviderIgnoresSequencersWithoutLevelEditorCurveEditorTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	FSequencerTestScope StandaloneScope;		// Not the level editor's.
	FSequencerTestScope LevelEditorScope(true);	// The level editor's, but with no Curve Editor.
	if (!StandaloneScope.Sequencer.IsValid() || !LevelEditorScope.Sequencer.IsValid())
	{
		AddError(TEXT("Could not create a sequencer."));
		return false;
	}

	const TSharedRef<FSequencerMarkingMenuProvider> SequencerProvider = MakeShared<FSequencerMarkingMenuProvider>();
	SequencerProvider->TrackSequencer(StandaloneScope.Sequencer.ToSharedRef());
	SequencerProvider->TrackSequencer(LevelEditorScope.Sequencer.ToSharedRef());
	const TSharedRef<FSequencerCurveEditorMarkingMenuProvider> Provider = MakeShared<FSequencerCurveEditorMarkingMenuProvider>(SequencerProvider);

	FToolMenuContext Context;
	TestFalse(TEXT("No level editor Curve Editor panel: no preview"), Provider->PopulatePreviewContext(Context));
	TestTrue(TEXT("A sequencer without a Curve Editor has no panel"), !FSequencerCurveEditorMarkingMenuProvider::FindCurveEditorPanel(*LevelEditorScope.Sequencer).IsValid());

	const TSharedRef<SWindow> Window = SNew(SWindow);
	FArrangedChildren Children(EVisibility::All);
	Children.AddWidget(EVisibility::Visible, FArrangedWidget(Window, FGeometry()));
	Children.AddWidget(EVisibility::Visible, FArrangedWidget(SNew(SBox), FGeometry()));
	FMarkingMenuInvocation Invocation;
	Invocation.WidgetPath = FWidgetPath(Window, Children);
	TestEqual(TEXT("Nothing matches without a level editor Curve Editor panel"), Provider->Match(Invocation), static_cast<int32>(INDEX_NONE));

	TestEqual(TEXT("Description"), Provider->GetDescription().ToString(), FString(TEXT("The Level Sequence Editor's Curve Editor")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerCurveEditorMenusResolveTest, "Editor.MarkingMenus.Sequencer.CurveEditorMenusResolve", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerCurveEditorMenusResolveTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered() || !FCurveEditorCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer and Curve Editor commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;
	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	const FCurveEditorCommands& Commands = FCurveEditorCommands::Get();

	// The real panel can not be built here, so a stub list stands in for its command list.
	const TSharedPtr<FUICommandInfo> EulerCommand = FindEulerFilterCommand();
	const bool bHasBlendSliders = UE::TweeningUtilsEditor::FTweeningUtilsCommands::IsRegistered();
	if (!bHasBlendSliders)
	{
		AddWarning(TEXT("The TweeningUtils commands are not registered, so the Blend Sliders entry was not checked"));
	}

	// The first generation maps the tween command; the second leaves it out to check the greyed entry.
	const TSharedPtr<FUICommandInfo> MappedCommands[] =
	{
		Commands.ZoomToFit, Commands.SmartSnapKeys, Commands.BakeCurve, EulerCommand,
	};
	const auto MakeStubList = [&MappedCommands, bHasBlendSliders](bool bInMapBlendNeighbor)
	{
		const TSharedRef<FUICommandList> StubList = MakeShared<FUICommandList>();
		for (const TSharedPtr<FUICommandInfo>& MappedCommand : MappedCommands)
		{
			if (MappedCommand.IsValid())
			{
				StubList->MapAction(MappedCommand, FExecuteAction::CreateLambda([]() {}));
			}
		}
		if (bInMapBlendNeighbor && bHasBlendSliders)
		{
			StubList->MapAction(UE::TweeningUtilsEditor::FTweeningUtilsCommands::Get().SetTweenBlendNeighbor, FExecuteAction::CreateLambda([]() {}));
		}
		return StubList;
	};

	FToolMenuContext Context;
	Context.AppendCommandList(MakeStubList(true));

	UToolMenu* MainMenu = UToolMenus::Get()->GenerateMenu(CurveEditorMainMenuName.Resolve(), Context);
	if (MainMenu == nullptr)
	{
		AddError(TEXT("Could not generate the Curve Editor Main menu."));
		return false;
	}

	const FMarkingMenuLayout MainLayout = UE::MarkingMenus::ResolveLayout(*MainMenu);
	const FExpectedSlot CommandSlots[] =
	{
		{ EMarkingMenuSlot::W, Commands.ZoomToFit },
		{ EMarkingMenuSlot::S, Commands.SmartSnapKeys },
	};
	SequencerProviderTest_ExpectSlots(*this, MainLayout, CommandSlots);

	struct FExpectedLabel
	{
		EMarkingMenuSlot Slot;
		FString Label;
	};
	const FExpectedLabel MainLabels[] =
	{
		{ EMarkingMenuSlot::W, TEXT("Zoom to Fit") },
		{ EMarkingMenuSlot::S, Commands.SmartSnapKeys.IsValid() ? Commands.SmartSnapKeys->GetLabel().ToString() : FString() },
	};
	for (const FExpectedLabel& ExpectedLabel : MainLabels)
	{
		const FMarkingMenuItem* LabelItem = MainLayout.GetSlotItem(ExpectedLabel.Slot);
		if (LabelItem != nullptr)
		{
			TestEqual(*FString::Printf(TEXT("%ls label"), ::LexToString(ExpectedLabel.Slot)), LabelItem->Label.ToString(), ExpectedLabel.Label);
		}
	}

	const FMarkingMenuItem* TangentsItem = MainLayout.GetSlotItem(EMarkingMenuSlot::E);
	if (TangentsItem != nullptr)
	{
		TestEqual(TEXT("E entry"), TangentsItem->EntryName, CurveEditorTangentsEntryName.Resolve());
		TestEqual(TEXT("E label"), TangentsItem->Label.ToString(), FString(TEXT("Tangents")));
		TestTrue(TEXT("E is a submenu"), TangentsItem->bIsSubMenu);
		TestEqual(TEXT("E opens the Key Interpolation menu"), TangentsItem->SubMenuName, InterpolationMenuName.Resolve());
	}
	else
	{
		AddError(TEXT("E is empty."));
	}

	if (bHasBlendSliders)
	{
		const FMarkingMenuItem* BlendSlidersItem = MainLayout.GetSlotItem(EMarkingMenuSlot::N);
		if (BlendSlidersItem != nullptr)
		{
			TestEqual(TEXT("N entry"), BlendSlidersItem->EntryName, BlendSlidersEntryName.Resolve());
			TestTrue(TEXT("N is a submenu"), BlendSlidersItem->bIsSubMenu);
			TestEqual(TEXT("N opens the Blend Sliders menu"), BlendSlidersItem->SubMenuName, BlendSlidersMenuName.Resolve());
			TestTrue(TEXT("N is enabled when the context maps a tween command"), BlendSlidersItem->IsEnabled());
		}
		else
		{
			AddError(TEXT("N is empty."));
		}
	}

	const FMarkingMenuItem* EulerItem = MainLayout.GetSlotItem(EMarkingMenuSlot::NW);
	if (EulerCommand.IsValid())
	{
		if (EulerItem != nullptr)
		{
			TestEqual(TEXT("NW entry"), EulerItem->EntryName, FName(TEXT("EulerFilter")));
			TestEqual(TEXT("NW label"), EulerItem->Label.ToString(), FString(TEXT("Euler Filter")));
			TestTrue(TEXT("NW action is bound"), EulerItem->Action.ExecuteAction.IsBound());
		}
		else
		{
			AddError(TEXT("NW is empty although the Euler filter is promoted."));
		}
	}
	else
	{
		AddWarning(TEXT("The Euler filter is not promoted, so its NW entry was not checked"));
	}

	TestNull(TEXT("Curve Editor Main NE is empty"), MainLayout.GetSlotItem(EMarkingMenuSlot::NE));
	TestNull(TEXT("Curve Editor Main SW is empty"), MainLayout.GetSlotItem(EMarkingMenuSlot::SW));
	TestNull(TEXT("Curve Editor Main SE is empty"), MainLayout.GetSlotItem(EMarkingMenuSlot::SE));
	if (MainLayout.Overflow.Num() == 1)
	{
		TestEqual(TEXT("Overflow holds Bake Curve"), MainLayout.Overflow[0].EntryName, Commands.BakeCurve.IsValid() ? Commands.BakeCurve->GetCommandName() : FName());
	}
	else
	{
		AddError(FString::Printf(TEXT("Curve Editor Main overflow holds %d items, expected 1."), MainLayout.Overflow.Num()));
	}

	// A context that maps no tween command (CurveEditorTools off) keeps the entry, greyed.
	if (bHasBlendSliders)
	{
		FToolMenuContext UnmappedContext;
		UnmappedContext.AppendCommandList(MakeStubList(false));

		UToolMenu* UnmappedMenu = UToolMenus::Get()->GenerateMenu(CurveEditorMainMenuName.Resolve(), UnmappedContext);
		if (UnmappedMenu == nullptr)
		{
			AddError(TEXT("Could not generate the Curve Editor Main menu without a tween command."));
			return false;
		}

		const FMarkingMenuLayout UnmappedLayout = UE::MarkingMenus::ResolveLayout(*UnmappedMenu);
		const FMarkingMenuItem* GreyedItem = UnmappedLayout.GetSlotItem(EMarkingMenuSlot::N);
		if (GreyedItem != nullptr)
		{
			TestEqual(TEXT("Unmapped N entry"), GreyedItem->EntryName, BlendSlidersEntryName.Resolve());
			TestTrue(TEXT("Unmapped N is greyed"), !GreyedItem->IsEnabled());
		}
		else
		{
			AddError(TEXT("N is missing when no tween command is mapped; it should be present and greyed."));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerCurveEditorTriggersUseTogglePlayChordTest, "Editor.MarkingMenus.Sequencer.CurveEditorTriggersUseTogglePlayChord", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerCurveEditorTriggersUseTogglePlayChordTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered() || !FCurveEditorCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer and Curve Editor commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;

	const FSequencerCommands& Commands = FSequencerCommands::Get();
	const TArray<FMarkingMenuTrigger> Triggers = IMarkingMenusModule::Get().GetTriggers();

	const FMarkingMenuTrigger* MainTrigger = Triggers.FindByPredicate([](const FMarkingMenuTrigger& InTrigger)
	{
		return InTrigger.Name == CurveEditorMainTriggerName.Resolve();
	});
	TestNotNull(TEXT("Curve Editor main trigger"), MainTrigger);
	if (MainTrigger != nullptr)
	{
		TestEqual(TEXT("Main provider"), MainTrigger->ProviderName, CurveEditorProviderName.Resolve());
		TestEqual(TEXT("Main menu"), MainTrigger->MenuName, CurveEditorMainMenuName.Resolve());
		TestTrue(TEXT("Main chord is Toggle Play"), MainTrigger->Command.Get() == Commands.TogglePlay.Get());
		TestTrue(TEXT("Main is key-only"), MainTrigger->MouseButton == EKeys::Invalid);
		TestTrue(TEXT("Main tap passes through"), MainTrigger->TapBehavior == EMarkingMenuTapBehavior::PassThrough);
		TestEqual(TEXT("Main display name"), MainTrigger->DisplayName.ToString(), FString(TEXT("Curve Editor")));
	}

	const FMarkingMenuTrigger* TangentsTrigger = Triggers.FindByPredicate([](const FMarkingMenuTrigger& InTrigger)
	{
		return InTrigger.Name == CurveEditorTangentsTriggerName.Resolve();
	});
	TestNotNull(TEXT("Curve Editor tangents trigger"), TangentsTrigger);
	if (TangentsTrigger != nullptr)
	{
		TestEqual(TEXT("Tangents provider"), TangentsTrigger->ProviderName, CurveEditorProviderName.Resolve());
		TestEqual(TEXT("Tangents menu is the shared Key Interpolation menu"), TangentsTrigger->MenuName, InterpolationMenuName.Resolve());
		TestTrue(TEXT("Tangents chord is Toggle Play"), TangentsTrigger->Command.Get() == Commands.TogglePlay.Get());
		TestTrue(TEXT("Tangents button is the right mouse button"), TangentsTrigger->MouseButton == EKeys::RightMouseButton);
		TestTrue(TEXT("Tangents tap passes through"), TangentsTrigger->TapBehavior == EMarkingMenuTapBehavior::PassThrough);
		TestEqual(TEXT("Tangents display name"), TangentsTrigger->DisplayName.ToString(), FString(TEXT("Curve Editor Tangents")));
	}

	// The trigger is registered only while the tween commands are.
	if (UE::TweeningUtilsEditor::FTweeningUtilsCommands::IsRegistered())
	{
		const FMarkingMenuTrigger* BlendSlidersTrigger = Triggers.FindByPredicate([](const FMarkingMenuTrigger& InTrigger)
		{
			return InTrigger.Name == CurveEditorBlendSlidersTriggerName.Resolve();
		});
		TestNotNull(TEXT("Curve Editor blend sliders trigger"), BlendSlidersTrigger);
		if (BlendSlidersTrigger != nullptr)
		{
			TestEqual(TEXT("Blend Sliders provider"), BlendSlidersTrigger->ProviderName, CurveEditorProviderName.Resolve());
			TestEqual(TEXT("Blend Sliders menu"), BlendSlidersTrigger->MenuName, BlendSlidersMenuName.Resolve());
			TestTrue(TEXT("Blend Sliders has no command"), !BlendSlidersTrigger->Command.IsValid());
			TestTrue(TEXT("Blend Sliders has no key"), BlendSlidersTrigger->MouseButton == EKeys::Invalid);
			TestTrue(TEXT("Blend Sliders tap passes through"), BlendSlidersTrigger->TapBehavior == EMarkingMenuTapBehavior::PassThrough);
			TestEqual(TEXT("Blend Sliders display name"), BlendSlidersTrigger->DisplayName.ToString(), FString(TEXT("Curve Editor Blend Sliders")));
		}
	}
	else
	{
		AddWarning(TEXT("The TweeningUtils commands are not registered, so the Blend Sliders trigger was not checked"));
	}

	TestTrue(TEXT("The Curve Editor provider is registered"), IMarkingMenusModule::Get().FindContextProvider(CurveEditorProviderName.Resolve()).IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerBlendSlidersMenuResolvesTest, "Editor.MarkingMenus.Sequencer.BlendSlidersMenuResolves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerBlendSlidersMenuResolvesTest::RunTest(const FString& Parameters)
{
	using UE::TweeningUtilsEditor::FTweeningUtilsCommands;

	if (!FTweeningUtilsCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires the TweeningUtils commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;
	using namespace UE::MarkingMenus::SequencerMenus::Tests::Provider;

	const FTweeningUtilsCommands& Commands = FTweeningUtilsCommands::Get();

	const FExpectedSlot Slots[] =
	{
		{ EMarkingMenuSlot::NW, Commands.ToggleOvershootMode },
		{ EMarkingMenuSlot::N, Commands.SetTweenBlendNeighbor },
		{ EMarkingMenuSlot::NE, Commands.SetTweenPushPull },
		{ EMarkingMenuSlot::W, Commands.SetTweenScaleFromNeighborLeft },
		{ EMarkingMenuSlot::E, Commands.SetTweenScaleFromNeighborRight },
		{ EMarkingMenuSlot::SW, Commands.SetTweenBlendToTrajectory },
		{ EMarkingMenuSlot::S, Commands.SetTweenSmoothRough },
		{ EMarkingMenuSlot::SE, Commands.SetTweenBlendEase },
	};
	const TSharedPtr<FUICommandInfo> OverflowCommands[] =
	{
		Commands.SetControlsToTween, Commands.SetTweenEasyEase, Commands.SetTweenBlendRelative, Commands.SetTweenTimeOffset,
		Commands.SetTweenBlendToNoise, Commands.SetTweenBlendToWave, Commands.SetTweenBlendToBuffer, Commands.SetTweenBlendToMirror,
	};

	// A stub list stands in for a host's; every command is mapped except, optionally, Blend To Mirror.
	const auto GenerateLayout = [&Slots, &OverflowCommands](bool bInMapMirror, FMarkingMenuLayout& OutLayout)
	{
		const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
		for (const FExpectedSlot& Slot : Slots)
		{
			CommandList->MapAction(Slot.Command, FExecuteAction::CreateLambda([]() {}));
		}
		for (const TSharedPtr<FUICommandInfo>& OverflowCommand : OverflowCommands)
		{
			if (bInMapMirror || OverflowCommand != FTweeningUtilsCommands::Get().SetTweenBlendToMirror)
			{
				CommandList->MapAction(OverflowCommand, FExecuteAction::CreateLambda([]() {}));
			}
		}

		FToolMenuContext Context;
		Context.AppendCommandList(CommandList);
		UToolMenu* Menu = UToolMenus::Get()->GenerateMenu(BlendSlidersMenuName.Resolve(), Context);
		if (Menu == nullptr)
		{
			return false;
		}
		OutLayout = UE::MarkingMenus::ResolveLayout(*Menu);
		return true;
	};

	FMarkingMenuLayout Layout;
	if (!GenerateLayout(true, Layout))
	{
		AddError(TEXT("Could not generate the Blend Sliders menu."));
		return false;
	}

	SequencerProviderTest_ExpectSlots(*this, Layout, Slots);

	if (Layout.Overflow.Num() == UE_ARRAY_COUNT(OverflowCommands))
	{
		for (int32 OverflowIndex = 0; OverflowIndex < UE_ARRAY_COUNT(OverflowCommands); ++OverflowIndex)
		{
			const FMarkingMenuItem& Item = Layout.Overflow[OverflowIndex];
			if (!OverflowCommands[OverflowIndex].IsValid())
			{
				AddError(FString::Printf(TEXT("Overflow %d has no command."), OverflowIndex));
				continue;
			}
			TestEqual(*FString::Printf(TEXT("Overflow %d entry"), OverflowIndex), Item.EntryName, OverflowCommands[OverflowIndex]->GetCommandName());
			TestTrue(*FString::Printf(TEXT("Overflow %d action is bound"), OverflowIndex), Item.Action.ExecuteAction.IsBound());
			if (OverflowIndex == 0)
			{
				TestEqual(TEXT("Tween label"), Item.Label.ToString(), FString(TEXT("Tween")));
			}
		}
	}
	else
	{
		AddError(FString::Printf(TEXT("Overflow holds %d items, expected %d."), Layout.Overflow.Num(), static_cast<int32>(UE_ARRAY_COUNT(OverflowCommands))));
	}

	// A host that doesn't map Blend To Mirror stands in here: the menu hides whatever the context leaves unmapped.
	FMarkingMenuLayout NoMirrorLayout;
	if (!GenerateLayout(false, NoMirrorLayout))
	{
		AddError(TEXT("Could not generate the Blend Sliders menu without Blend To Mirror."));
		return false;
	}
	TestEqual(TEXT("Overflow without Blend To Mirror"), NoMirrorLayout.Overflow.Num(), 7);
	for (const FMarkingMenuItem& Item : NoMirrorLayout.Overflow)
	{
		if (Commands.SetTweenBlendToMirror.IsValid())
		{
			TestTrue(TEXT("Blend To Mirror is not in Overflow"), Item.EntryName != Commands.SetTweenBlendToMirror->GetCommandName());
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenusSequencerCurveEditorSuggestsCommandsTest, "Editor.MarkingMenus.Sequencer.CurveEditorSuggestsCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkingMenusSequencerCurveEditorSuggestsCommandsTest::RunTest(const FString& Parameters)
{
	if (!FSequencerCommands::IsRegistered() || !FCurveEditorCommands::IsRegistered())
	{
		AddWarning(TEXT("Requires Sequencer and Curve Editor commands, which are not registered without rendering"));
		return true;
	}

	using namespace UE::MarkingMenus::SequencerMenus;

	const FName MenuNames[] = { CurveEditorMainMenuName.Resolve(), InterpolationMenuName.Resolve() };
	for (const FName MenuName : MenuNames)
	{
		const TArray<FName> Contexts = IMarkingMenusModule::Get().GetSuggestedCommandContexts(MenuName);
		TestTrue(*FString::Printf(TEXT("%s suggests Curve Editor"), *MenuName.ToString()), Contexts.Contains(CurveEditorCommandContextName.Resolve()));
		TestTrue(*FString::Printf(TEXT("%s suggests Sequencer"), *MenuName.ToString()), Contexts.Contains(CommandContextName.Resolve()));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
