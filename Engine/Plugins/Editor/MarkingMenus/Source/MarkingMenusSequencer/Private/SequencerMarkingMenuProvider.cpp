// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerMarkingMenuProvider.h"

#include "Delegates/Delegate.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "ISequencer.h"
#include "Internationalization/Internationalization.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/ArrangedWidget.h"
#include "Layout/WidgetPath.h"
#include "MarkingMenuTypes.h"
#include "MarkingMenusSequencerNames.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "SequencerToolMenuContext.h"
#include "Styling/AppStyle.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "ToolMenuContext.h"
#include "ToolMenuSection.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SWidget.h"

#define LOCTEXT_NAMESPACE "MarkingMenusSequencerProvider"

namespace UE::MarkingMenus::SequencerMenus::Private::Provider
{
	/** The index of the deepest path widget that is a sequencer's widget, with that sequencer in OutSequencerIndex. */
	static int32 SequencerProvider_FindMatch(const FWidgetPath& InPath, TConstArrayView<TSharedRef<ISequencer>> InSequencers, int32& OutSequencerIndex)
	{
		OutSequencerIndex = INDEX_NONE;

		for (int32 PathIndex = InPath.Widgets.Num() - 1; PathIndex >= 0; --PathIndex)
		{
			const SWidget* PathWidget = &InPath.Widgets[PathIndex].Widget.Get();
			for (int32 SequencerIndex = 0; SequencerIndex < InSequencers.Num(); ++SequencerIndex)
			{
				const TSharedRef<SWidget> SequencerWidget = InSequencers[SequencerIndex]->GetSequencerWidget();
				if (PathWidget == &SequencerWidget.Get())
				{
					OutSequencerIndex = SequencerIndex;
					return PathIndex;
				}
			}
		}
		return INDEX_NONE;
	}

	static void SequencerProvider_PopulateSequencerContext(const TSharedRef<ISequencer>& InSequencer, FToolMenuContext& OutContext)
	{
		// The open menu keeps this context alive, so it may only reference the sequencer weakly.
		USequencerToolMenuContext* SequencerContext = NewObject<USequencerToolMenuContext>();
		SequencerContext->WeakSequencer = InSequencer;
		OutContext.AddObject(SequencerContext);

		OutContext.AppendCommandList(InSequencer->GetCommandBindings(ESequencerCommandBindings::Sequencer));
	}
}

int32 FSequencerMarkingMenuProvider::Match(const FMarkingMenuInvocation& InInvocation) const
{
	return FindSequencerWidgetIndex(InInvocation.WidgetPath, GetLiveSequencers());
}

void FSequencerMarkingMenuProvider::PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const
{
	using namespace UE::MarkingMenus::SequencerMenus::Private::Provider;

	const TArray<TSharedRef<ISequencer>> LiveSequencers = GetLiveSequencers();
	int32 SequencerIndex = INDEX_NONE;
	if (SequencerProvider_FindMatch(InInvocation.WidgetPath, LiveSequencers, SequencerIndex) == INDEX_NONE)
	{
		return;
	}

	SequencerProvider_PopulateSequencerContext(LiveSequencers[SequencerIndex], OutContext);
}

bool FSequencerMarkingMenuProvider::PopulatePreviewContext(FToolMenuContext& OutContext) const
{
	using namespace UE::MarkingMenus::SequencerMenus::Private::Provider;

	const TArray<TSharedRef<ISequencer>> LiveSequencers = GetLiveSequencers();
	if (LiveSequencers.IsEmpty())
	{
		return false;
	}

	SequencerProvider_PopulateSequencerContext(LiveSequencers[0], OutContext);
	return true;
}

FText FSequencerMarkingMenuProvider::GetDescription() const
{
	return LOCTEXT("SequencerPanelsDescription", "Sequencer panels");
}

void FSequencerMarkingMenuProvider::TrackSequencer(TSharedRef<ISequencer> InSequencer)
{
	for (const TWeakPtr<ISequencer>& TrackedSequencer : TrackedSequencers)
	{
		if (TrackedSequencer.HasSameObject(&InSequencer.Get()))
		{
			return;
		}
	}

	TrackedSequencers.Add(InSequencer);
	InSequencer->OnCloseEvent().AddSP(this, &FSequencerMarkingMenuProvider::OnSequencerClosed);
}

void FSequencerMarkingMenuProvider::AppendLevelEditorSequencerCommands(FToolMenuContext& OutContext) const
{
	for (const TSharedRef<ISequencer>& Sequencer : GetLiveSequencers())
	{
		if (Sequencer->IsLevelEditorSequencer())
		{
			OutContext.AppendCommandList(Sequencer->GetCommandBindings(ESequencerCommandBindings::Shared));
		}
	}
}

bool FSequencerMarkingMenuProvider::AddCameraCutsEntry(FToolMenuSection& InSection) const
{
	// FCameraCutTrackCommands is private to MovieSceneTools and registered only while a camera cut track editor exists.
	const TSharedPtr<FUICommandInfo> LockCameraCommand = FInputBindingManager::Get().FindCommandInContext(TEXT("CameraCutTrack"), TEXT("ToggleLockCamera"));
	if (!LockCameraCommand.IsValid())
	{
		return false;
	}

	for (const TSharedRef<ISequencer>& Sequencer : GetLiveSequencers())
	{
		if (!Sequencer->IsLevelEditorSequencer())
		{
			continue;
		}

		const UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
		const UMovieScene* MovieScene = Sequence != nullptr ? Sequence->GetMovieScene() : nullptr;
		if (MovieScene == nullptr || MovieScene->GetCameraCutTrack() == nullptr)
		{
			continue;
		}

		const TSharedPtr<FUICommandList> Bindings = Sequencer->GetCommandBindings(ESequencerCommandBindings::Sequencer);
		if (!Bindings.IsValid() || Bindings->GetActionForCommand(LockCameraCommand) == nullptr)
		{
			continue;
		}

		// An open menu can outlive the sequencer and the command, so the actions hold both weakly. Running the command
		// through the sequencer's own list, rather than setting the lock directly, keeps Restore Cinematic Viewports in step.
		const TWeakPtr<ISequencer> WeakSequencer = Sequencer;
		const TWeakPtr<FUICommandInfo> WeakCommand = LockCameraCommand;

		const FUIAction Action(
			FExecuteAction::CreateLambda([WeakSequencer, WeakCommand]()
			{
				const TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin();
				const TSharedPtr<FUICommandInfo> PinnedCommand = WeakCommand.Pin();
				if (!PinnedSequencer.IsValid() || !PinnedCommand.IsValid())
				{
					return;
				}

				const TSharedPtr<FUICommandList> PinnedBindings = PinnedSequencer->GetCommandBindings(ESequencerCommandBindings::Sequencer);
				if (PinnedBindings.IsValid())
				{
					PinnedBindings->ExecuteAction(PinnedCommand.ToSharedRef());
				}
			}),
			FCanExecuteAction::CreateLambda([WeakSequencer, WeakCommand]()
			{
				const TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin();
				const TSharedPtr<FUICommandInfo> PinnedCommand = WeakCommand.Pin();
				if (!PinnedSequencer.IsValid() || !PinnedCommand.IsValid())
				{
					return false;
				}

				const TSharedPtr<FUICommandList> PinnedBindings = PinnedSequencer->GetCommandBindings(ESequencerCommandBindings::Sequencer);
				return PinnedBindings.IsValid() && PinnedBindings->GetActionForCommand(PinnedCommand) != nullptr;
			}),
			FIsActionChecked::CreateLambda([WeakSequencer]()
			{
				const TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin();
				return PinnedSequencer.IsValid() && PinnedSequencer->IsPerspectiveViewportCameraCutEnabled();
			}));

		InSection.AddMenuEntry(
			UE::MarkingMenus::SequencerMenus::CamerasCameraCutsEntryName.Resolve(),
			LOCTEXT("CameraCutsLabel", "Camera Cuts"),
			LOCTEXT("CameraCutsTooltip", "Lock the viewport to the sequence's camera cuts"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Sequencer.Outliner.CameraLock"),
			Action,
			EUserInterfaceActionType::ToggleButton);
		return true;
	}

	return false;
}

int32 FSequencerMarkingMenuProvider::FindSequencerWidgetIndex(const FWidgetPath& InPath, TConstArrayView<TSharedRef<ISequencer>> InSequencers)
{
	using namespace UE::MarkingMenus::SequencerMenus::Private::Provider;

	int32 SequencerIndex = INDEX_NONE;
	return SequencerProvider_FindMatch(InPath, InSequencers, SequencerIndex);
}

void FSequencerMarkingMenuProvider::OnSequencerClosed(TSharedRef<ISequencer> InSequencer)
{
	const ISequencer* ClosedSequencer = &InSequencer.Get();
	TrackedSequencers.RemoveAll([ClosedSequencer](const TWeakPtr<ISequencer>& InTrackedSequencer)
	{
		return InTrackedSequencer.HasSameObject(ClosedSequencer);
	});
}

TArray<TSharedRef<ISequencer>> FSequencerMarkingMenuProvider::GetLiveSequencers() const
{
	TArray<TSharedRef<ISequencer>> LiveSequencers;
	LiveSequencers.Reserve(TrackedSequencers.Num());

	TrackedSequencers.RemoveAll([&LiveSequencers](const TWeakPtr<ISequencer>& InTrackedSequencer)
	{
		const TSharedPtr<ISequencer> Sequencer = InTrackedSequencer.Pin();
		if (!Sequencer.IsValid())
		{
			return true;
		}
		LiveSequencers.Add(Sequencer.ToSharedRef());
		return false;
	});
	return LiveSequencers;
}

#undef LOCTEXT_NAMESPACE
