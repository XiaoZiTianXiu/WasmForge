// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineEdMode.h"
#include "AnimGenOfflineAnimationCacheManager.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineFootContactDrawing.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineTargetHitProxies.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "AnimGenOfflineTrajectoryDrawing.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "CoreGlobals.h"
#include "DrawDebugLibrary.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EditorViewportClient.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "Misc/TransactionObjectEvent.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectGlobals.h"
#include "ISequencer.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/Extensions/ITrackExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ViewModel.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineEdMode"

namespace
{
	// Resolve the editor object for a section through the module so we hit the same cached instance
	// the rest of the plugin sees. Returns null if the section or its generator is missing.
	UAnimGenOfflinePoseGeneratorEditor* GetEditorForSection(UAnimGenOfflineGeneratorSection* Section)
	{
		if (!Section)
		{
			return nullptr;
		}
		UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
		if (!PoseGenerator)
		{
			return nullptr;
		}
		return UE::AnimGenOffline::FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(PoseGenerator);
	}

	// A transaction on a Control Rig parameter track or anything outered to it (sections, rig instance)
	// is a pose-only edit: the rig writes bone transforms and never moves the bound actor's transform.
	bool IsControlRigParameterTrackTransaction(const UObject* Object)
	{
		return Object->IsInA(UMovieSceneControlRigParameterTrack::StaticClass());
	}

	// The MovieScene a tracked sequencer is focused on, or null when the sequencer is gone or resolves
	// no focused MovieScene. Edits are attributed within the focused MovieScene only: subsequence edits
	// deliberately never arm a regenerate, on every notification path.
	UMovieScene* GetFocusedMovieScene(const TWeakPtr<ISequencer>& InSequencer)
	{
		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		const UMovieSceneSequence* Sequence = SequencerPtr.IsValid() ? SequencerPtr->GetFocusedMovieSceneSequence() : nullptr;
		return Sequence ? Sequence->GetMovieScene() : nullptr;
	}

	// The generator section that owns Object: the section itself, its instanced pose generator, or a
	// channel on either. Null when the object is not generator-section data.
	UAnimGenOfflineGeneratorSection* ResolveOwningGeneratorSection(UObject* Object)
	{
		UAnimGenOfflineGeneratorSection* OwningSection = Cast<UAnimGenOfflineGeneratorSection>(Object);
		if (OwningSection == nullptr)
		{
			OwningSection = Object->GetTypedOuter<UAnimGenOfflineGeneratorSection>();
		}
		return OwningSection;
	}

	// Walk a component possessable up to its owning actor binding, so a component track edit
	// attributes to the same character as its actor tracks.
	FGuid ResolveTopLevelBinding(UMovieScene& MovieScene, FGuid Binding)
	{
		while (Binding.IsValid())
		{
			const FMovieScenePossessable* Possessable = MovieScene.FindPossessable(Binding);
			if (Possessable == nullptr || !Possessable->GetParent().IsValid())
			{
				break;
			}
			Binding = Possessable->GetParent();
		}
		return Binding;
	}

	// The top-level binding that owns the track containing Object, or invalid when the object is not
	// part of a bound track (root tracks, the MovieScene itself).
	FGuid ResolveBindingForMovieSceneObject(UMovieScene& MovieScene, UObject* Object)
	{
		const UMovieSceneTrack* Track = Cast<UMovieSceneTrack>(Object);
		if (Track == nullptr)
		{
			Track = Object->GetTypedOuter<UMovieSceneTrack>();
		}
		FGuid Binding;
		if (Track == nullptr || !MovieScene.FindTrackBinding(*Track, Binding))
		{
			return FGuid();
		}
		return ResolveTopLevelBinding(MovieScene, Binding);
	}

	// True when CharacterBinding has an attach track section constrained to TargetBinding. Edits on
	// the target (the trajectory spline rail) change the character's sampled trajectory too.
	bool IsBindingAttachedTo(UMovieScene& MovieScene, const FGuid& CharacterBinding, const FGuid& TargetBinding)
	{
		const FMovieSceneBinding* Binding = MovieScene.FindBinding(CharacterBinding);
		if (Binding == nullptr)
		{
			return false;
		}
		for (const UMovieSceneTrack* Track : Binding->GetTracks())
		{
			const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
			if (AttachTrack == nullptr)
			{
				continue;
			}
			for (const UMovieSceneSection* TrackSection : AttachTrack->GetAllSections())
			{
				const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(TrackSection);
				if (AttachSection != nullptr &&
					ResolveTopLevelBinding(MovieScene, AttachSection->GetConstraintBindingID().GetGuid()) == TargetBinding)
				{
					return true;
				}
			}
		}
		return false;
	}

	// The first generator section on Track, preferring one whose range contains the playhead so a
	// track-level selection lights up the section the user is scrubbing over.
	UAnimGenOfflineGeneratorSection* FindAnimGenSectionOnTrack(const UMovieSceneTrack& Track, FFrameNumber PlayheadFrame)
	{
		UAnimGenOfflineGeneratorSection* FirstSection = nullptr;
		for (UMovieSceneSection* TrackSection : Track.GetAllSections())
		{
			UAnimGenOfflineGeneratorSection* AnimGenSection = Cast<UAnimGenOfflineGeneratorSection>(TrackSection);
			if (AnimGenSection == nullptr)
			{
				continue;
			}
			if (AnimGenSection->GetRange().Contains(PlayheadFrame))
			{
				return AnimGenSection;
			}
			if (FirstSection == nullptr)
			{
				FirstSection = AnimGenSection;
			}
		}
		return FirstSection;
	}

	// Collect every AnimGenOffline section the selection implies: selected sections, owners of selected
	// keys and channel rows, and all generator sections of selected track rows. Appends unique, no reset.
	// With bFirstMatchOnly the walk stops at the first source that yields a section, and a track row
	// contributes only its playhead section, so OutSections[0] is the active section of the selection.
	void CollectAnimGenSectionsInSelection(ISequencer& Sequencer, bool bFirstMatchOnly,
		TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
	{
		using namespace UE::Sequencer;

		const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer.GetViewModel();
		if (!ViewModel)
		{
			return;
		}
		const TSharedPtr<FSequencerSelection> Selection = ViewModel->GetSelection();
		if (!Selection)
		{
			return;
		}

		auto AddUniqueAnimGenSection = [&OutSections](UMovieSceneSection* Section)
		{
			if (UAnimGenOfflineGeneratorSection* AnimGenSection = Cast<UAnimGenOfflineGeneratorSection>(Section))
			{
				OutSections.AddUnique(AnimGenSection);
			}
		};

		// Directly selected sections, from the track-area selection filtered by FSectionModel
		// (GetSelectedSections() does the same but isn't SEQUENCER_API). Selected keys are handled below.
		for (const TViewModelPtr<FSectionModel>& SectionModel : Selection->TrackArea.Filter<FSectionModel>())
		{
			if (SectionModel)
			{
				AddUniqueAnimGenSection(SectionModel->GetSection());
			}
		}
		if (bFirstMatchOnly && !OutSections.IsEmpty())
		{
			return;
		}

		// Sections that own any selected key. Drag operations keep keys selected throughout, so this
		// covers the drag case as well as a static key selection.
		for (const FKeyHandle& Key : Selection->KeySelection)
		{
			if (const TViewModelPtr<FChannelModel> ChannelModel = Selection->KeySelection.GetModelForKey(Key))
			{
				AddUniqueAnimGenSection(ChannelModel->GetSection());
			}
		}
		if (bFirstMatchOnly && !OutSections.IsEmpty())
		{
			return;
		}

		// Channel rows in the outliner are channel-group nodes that span all sections sharing the
		// channel name, so every per-section channel model contributes its section.
		for (const TViewModelPtr<FChannelGroupModel>& ChannelGroup : Selection->Outliner.Filter<FChannelGroupModel>())
		{
			if (!ChannelGroup)
			{
				continue;
			}
			for (const TWeakViewModelPtr<FChannelModel>& WeakChannel : ChannelGroup->GetChannels())
			{
				if (const TViewModelPtr<FChannelModel> ChannelModel = WeakChannel.Pin())
				{
					AddUniqueAnimGenSection(ChannelModel->GetSection());
				}
			}
		}
		if (bFirstMatchOnly && !OutSections.IsEmpty())
		{
			return;
		}

		// Any other selected outliner row resolves to its owning track, which contributes all of its
		// generator sections, so a selected track node or category lights up the whole track.
		const FFrameNumber PlayheadFrame = Sequencer.GetLocalTime().Time.FloorToFrame();
		for (const TWeakViewModelPtr<IOutlinerExtension>& WeakOutlinerNode : Selection->Outliner)
		{
			const TViewModelPtr<IOutlinerExtension> OutlinerNode = WeakOutlinerNode.Pin();
			if (!OutlinerNode)
			{
				continue;
			}
			const TViewModelPtr<ITrackExtension> TrackNode = OutlinerNode.AsModel()->FindAncestorOfType<ITrackExtension>(true);
			if (!TrackNode || TrackNode->GetTrack() == nullptr)
			{
				continue;
			}
			if (bFirstMatchOnly)
			{
				if (UAnimGenOfflineGeneratorSection* AnimGenSection = FindAnimGenSectionOnTrack(*TrackNode->GetTrack(), PlayheadFrame))
				{
					OutSections.AddUnique(AnimGenSection);
					return;
				}
				continue;
			}
			for (UMovieSceneSection* TrackSection : TrackNode->GetTrack()->GetAllSections())
			{
				AddUniqueAnimGenSection(TrackSection);
			}
		}
	}

	// The active AnimGenOffline section of the sequencer's selection: a directly selected section, the
	// owner of a selected key or channel row, or any outliner row under a generator track. Keeps the
	// section active when the user clicks the track node, a category, or a channel instead.
	UAnimGenOfflineGeneratorSection* FindAnimGenSectionInSelection(ISequencer& Sequencer)
	{
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		CollectAnimGenSectionsInSelection(Sequencer, /*bFirstMatchOnly*/ true, Sections);
		return Sections.IsEmpty() ? nullptr : Sections[0];
	}

	// The stored pose keyframe carrying the merged key tick, either as its identity or as one of the
	// source ticks that snapped to its grid frame. Returns nullptr when the tick no longer resolves.
	const FAnimGenOfflineTargetPoseKeyframe* FindPoseKeyframeForTick(const UAnimGenOfflineGeneratorSection& Section, FFrameNumber KeyTick)
	{
		for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Section.GetTargetPoseData().PoseKeyframes)
		{
			if (Keyframe.KeyTick == KeyTick || Keyframe.SourceKeyTicks.Contains(KeyTick))
			{
				return &Keyframe;
			}
		}
		return nullptr;
	}

	// Drop the per-section draw scratch entries whose section no longer exists.
	template <typename ScratchType>
	void RemoveStaleSectionScratch(TMap<TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>, ScratchType>& ScratchMap)
	{
		for (auto ScratchIt = ScratchMap.CreateIterator(); ScratchIt; ++ScratchIt)
		{
			if (!ScratchIt.Key().IsValid())
			{
				ScratchIt.RemoveCurrent();
			}
		}
	}
}

namespace UE::AnimGenOffline
{
	const FEditorModeID FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator(TEXT("EM_AnimGenOfflineGenerator"));

	void FAnimGenOfflineGeneratorEdMode::Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_EdModeRender);
		FEdMode::Render(View, Viewport, PDI);

		// The selected section's Instanced pose generator can be re-instanced without a selection change,
		// so this may resolve a fresh editor. Re-notify it here to restore selection-gated state.
		UAnimGenOfflineGeneratorSection* ActiveSection = SelectedSection.Get();
		UAnimGenOfflinePoseGeneratorEditor* ActiveEditor = GetEditorForSection(ActiveSection);
		if (ActiveEditor && ActiveEditor != NotifiedPoseGeneratorEditor.Get())
		{
			NotifyActiveSectionChanged(ActiveEditor, ActiveSection, SelectedSequencer);
		}

		const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
		if (UserState == nullptr || !UserState->IsDrawingEnabled())
		{
			return;
		}

		// Game View (the G key) hides all editor-only visuals, so skip the section drawing like the
		// Control Rig edit mode does. Tick keeps the reconcile and auto-generate running regardless.
		const FEditorViewportClient* ViewportClient = Viewport ? static_cast<FEditorViewportClient*>(Viewport->GetClient()) : nullptr;
		if (ViewportClient && ViewportClient->IsInGameView())
		{
			return;
		}

		BuildSectionDrawList();
		if (SectionDrawList.IsEmpty())
		{
			return;
		}

		// Resample the live target-pose preview once before any section draws. The reconcile itself runs
		// in Tick too, so it covers sections that are not drawn.
		ReconcilePendingTargetPoses();

		// Wrap the viewport PDI once. The drawer is a throwaway adapter and is null safe, so it is fine
		// to pass even when PDI is null.
		const FDebugDrawer Drawer(PDI);
		for (const FSectionDrawEntry& DrawEntry : SectionDrawList)
		{
			UAnimGenOfflineGeneratorSection* Section = DrawEntry.Section;
			if (Section == nullptr)
			{
				continue;
			}

			UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
			UAnimGenOfflinePoseGeneratorEditor* PoseGeneratorEditor = GetEditorForSection(Section);
			if (!PoseGenerator || !PoseGeneratorEditor)
			{
				continue;
			}

			// Pinned for this draw only, the entry itself must not keep the sequencer alive.
			const TSharedPtr<ISequencer> SequencerPtr = DrawEntry.Sequencer.Pin();

			PoseGeneratorEditor->Render(View, Viewport, Drawer);

			// Draw the planted foot-contact markers of the last generation. A generator opts out via
			// GetSupportsFootContacts(), and the global Draw Footsteps toggle overrides the section flag.
			if (PDI && PoseGenerator->GetSupportsFootContacts() && Section->ShouldShowFootContacts() && UserState->ShouldDrawFootContacts())
			{
				DrawFootContactDebugData(Drawer, Section->GetFootContactDebugData(), *Section, SequencerPtr, FootContactDrawScratch);
			}

			// Draw the travel path of the generated motion. Only draws when the generated motion drives
			// the actor, so a generation that followed the Sequencer trajectory renders nothing.
			if (PDI && PoseGenerator->GetSupportsTrajectoryDrivenActor() && UserState->ShouldDrawGeneratedTrajectory())
			{
				DrawGeneratedTrajectory(Drawer, *Section);
			}

			// Target poses and transforms. Shared across all generator types that opt in via GetSupportsTargetPoses().
			if (PDI && PoseGenerator->GetSupportsTargetPoses() && SequencerPtr.IsValid())
			{
				const TOptional<FFrameNumber> SelectedMarkerTick = (SelectedTransformSection.Get() == Section)
					? SelectedTransformKeyTick
					: TOptional<FFrameNumber>();

				// The retarget debug overlay visualizes the poses the model was given, so it follows the
				// global Draw Target Poses toggle together with the ghosts themselves.
				if (UserState->ShouldDrawTargetPoses())
				{
					DrawTargetPoseDebugData(Drawer, PDI, Section->GetTargetPoseData(), *Section, SequencerPtr,
						TargetPoseDrawScratchPerSection.FindOrAdd(Section));

					if (Section->ShouldShowRetargetDebug())
					{
						DrawRetargetDebugData(Drawer, *Section, SequencerPtr, RetargetDebugDrawScratchPerSection.FindOrAdd(Section));
					}
				}

				if (UserState->ShouldDrawTargetTransforms() && PoseGenerator->GetUsesTargetTransforms())
				{
					DrawTargetTransformMarkers(Drawer, PDI, Section->GetTargetPoseData(), *Section, SequencerPtr, SelectedMarkerTick);
				}
			}
		}
	}

	void FAnimGenOfflineGeneratorEdMode::BuildSectionDrawList()
	{
		// Render runs once per viewport, and the scan walks every binding and track of every tracked
		// sequence, so the list is built once and the remaining viewports of the frame reuse it.
		if (SectionDrawListFrame == GFrameCounter)
		{
			return;
		}
		SectionDrawListFrame = GFrameCounter;

		SectionDrawList.Reset();

		const bool bDrawAllSections = GetDefault<UAnimGenOfflineEditorUserState>()->ShouldDrawAllSections();
		for (const FSequencerEntry& Entry : SequencerEntries)
		{
			const TSharedPtr<ISequencer> SequencerPtr = Entry.Sequencer.Pin();
			if (!SequencerPtr)
			{
				continue;
			}

			if (bDrawAllSections)
			{
				FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*SequencerPtr, SectionDrawScratch);
			}
			else
			{
				SectionDrawScratch.Reset();
				CollectAnimGenSectionsInSelection(*SequencerPtr, /*bFirstMatchOnly*/ false, SectionDrawScratch);
			}

			SectionDrawList.Reserve(SectionDrawList.Num() + SectionDrawScratch.Num());
			for (UAnimGenOfflineGeneratorSection* Section : SectionDrawScratch)
			{
				if (Section != nullptr)
				{
					SectionDrawList.Add({Section, Entry.Sequencer});
				}
			}
		}

		// Sections carrying an active viewport interaction keep drawing while deselected, so a persisting
		// viewport marker selection or pose edit state never points at invisible visuals.
		auto AddInteractionSection = [this](UAnimGenOfflineGeneratorSection* Section)
		{
			if (Section == nullptr || SectionDrawList.ContainsByPredicate(
				[Section](const FSectionDrawEntry& DrawEntry)
				{
					return DrawEntry.Section == Section;
				}))
			{
				return;
			}
			const TWeakPtr<ISequencer> SequencerWeak = FindSequencerForSection(Section);
			if (SequencerWeak.IsValid())
			{
				SectionDrawList.Add({Section, SequencerWeak});
			}
		};
		AddInteractionSection(SelectedTransformSection.Get());
		AddInteractionSection(PoseEditState.Section.Get());

		RemoveStaleSectionScratch(TargetPoseDrawScratchPerSection);
		RemoveStaleSectionScratch(RetargetDebugDrawScratchPerSection);
		RemoveStaleSectionScratch(RetargetDebugPoseDataSerialPerSection);
	}

	TWeakPtr<ISequencer> FAnimGenOfflineGeneratorEdMode::FindSequencerForSection(const UAnimGenOfflineGeneratorSection* Section) const
	{
		if (Section == nullptr)
		{
			return TWeakPtr<ISequencer>();
		}
		const UMovieScene* OwningMovieScene = Section->GetTypedOuter<UMovieScene>();
		if (OwningMovieScene == nullptr)
		{
			return TWeakPtr<ISequencer>();
		}
		for (const FSequencerEntry& Entry : SequencerEntries)
		{
			if (GetFocusedMovieScene(Entry.Sequencer) == OwningMovieScene)
			{
				return Entry.Sequencer;
			}
		}
		return TWeakPtr<ISequencer>();
	}

	void FAnimGenOfflineGeneratorEdMode::Tick(FEditorViewportClient* ViewportClient, float DeltaTime)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_EdModeTick);
		FEdMode::Tick(ViewportClient, DeltaTime);

		// A binding removed without a Sequencer notification, such as from a script, is picked up here.
		for (FSequencerEntry& Entry : SequencerEntries)
		{
			if (ApplyRemovedSplinePlacements(Entry))
			{
				if (const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin())
				{
					EntrySequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
				}
			}
		}

		// Reconcile pending target-pose edits for every generator section, selected or not. A key added
		// through a channel row's add-key button must pin the rig pose even with nothing selected.
		ReconcilePendingTargetPoses();
		ControlRigPoseListener.UpdateGeneratedPoses();

		// Drop the marker selection and the pose edit state when their stored keyframe no longer exists or
		// its markers are hidden, covering key deletion, undo, section removal, and the draw and generator toggles.
		const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
		const UAnimGenOfflineGeneratorSection* MarkerSection = SelectedTransformSection.Get();
		const bool bTransformMarkersInUse = MarkerSection && MarkerSection->GetPoseGenerator()
			&& MarkerSection->GetPoseGenerator()->GetUsesTargetTransforms();
		if (SelectedTransformKeyTick.IsSet() && !bTrackingMarkerDrag
			&& (!UserState->ShouldDrawTargetTransforms() || !bTransformMarkersInUse
				|| ResolveSelectedTransformKeyframe() == nullptr))
		{
			ClearTransformMarkerSelection();
		}
		if (PoseEditState.bActive)
		{
			const UAnimGenOfflineGeneratorSection* PoseEditSection = PoseEditState.Section.Get();
			if (!PoseEditSection || FindPoseKeyframeForTick(*PoseEditSection, PoseEditState.MergedKeyTick) == nullptr)
			{
				ExitTargetPoseEditState();
			}
		}

		// Fire the debounced auto-generate once edits have settled. The manager cancels any in-flight job
		// for a section and restarts it, so the result refreshes live as the user keeps editing. Runs here
		// rather than in Render so it fires even when no section is selected (e.g. spline-only edits).
		// A gizmo drag keeps a transaction open until mouse release, so hold armed sections while one is
		// active or applying the result would stomp the transform still being edited.
		const bool bTransactionActive = GEditor != nullptr && GEditor->IsTransactionActive();

		// Keep the pre-edit rig channel values current while no edit is in flight, so the next target pose
		// stamp pins the neighboring poses as they were before the edit. Rig key drops onto a target keyed frame
		// that ended without a notification land their held target key moves here as well.
		if (!bTransactionActive)
		{
			ControlRigPoseListener.ResolvePendingKeyMoveOverwrites();
			ControlRigPoseListener.RefreshPreEditChannelValues();
		}

		// Redo the retarget for characters whose skeletal mesh was swapped. Deliberately not on the
		// auto-generate queue: the re-bake reuses stored frame data, so it runs with auto-generate off too.
		if (bRetargetCheckPending && !bTransactionActive && CanArmAutoGenerate())
		{
			bRetargetCheckPending = false;
			RefreshSectionsForStaleRetargets();
		}

		if (!GetDefault<UAnimGenOfflineEditorUserState>()->IsLiveUpdateEnabled())
		{
			AutoGenerateDirty.Reset();
		}
		else if (!bTransactionActive && AutoGenerateDirty.Num() > 0 && (FPlatformTime::Seconds() - AutoGenerateDirtyTime) >= AutoGenerateDebounceSeconds)
		{
			if (FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager())
			{
				for (const FAutoGenerateDirtyEntry& Entry : AutoGenerateDirty)
				{
					if (UAnimGenOfflineGeneratorSection* DirtySection = Entry.Section.Get();
						DirtySection && DirtySection->GetAutoGenerateOnChange())
					{
						// Live regen leaves the timeline untouched and pushes no undo transaction or toast.
						Manager->RequestRegenerate(DirtySection, Entry.Sequencer, /*bInteractive*/ false, Entry.bTrajectoryDirty);
					}
				}
			}
			AutoGenerateDirty.Reset();
		}
	}

	void FAnimGenOfflineGeneratorEdMode::Enter()
	{
		FEdMode::Enter();

		if (Owner)
		{
			ModeChangedHandle = Owner->OnEditorModeIDChanged().AddLambda(
				[this](const FEditorModeID& ModeID, bool bIsEnteringMode)
				{
					// A mode activated after us wins the widget arbitration, so re-assert while one of our
					// targets holds the gizmo. Skip the events EnsureWidgetPriority raises itself.
					if (bIsEnteringMode && !bReorderingSelf && ModeID != EM_AnimGenOfflineGenerator &&
						SelectedTransformKeyTick.IsSet())
					{
						EnsureWidgetPriority();
					}
				});
		}
	}

	void FAnimGenOfflineGeneratorEdMode::Exit()
	{
		if (Owner && ModeChangedHandle.IsValid())
		{
			Owner->OnEditorModeIDChanged().Remove(ModeChangedHandle);
		}
		ModeChangedHandle.Reset();

		// Close a marker-drag transaction the mode exit interrupted, so no transaction dangles.
		if (bMarkerDragMadeChange && GEditor)
		{
			GEditor->EndTransaction();
		}
		bMarkerDragMadeChange = false;
		bTrackingMarkerDrag = false;
		ClearTransformMarkerSelection();
		ExitTargetPoseEditState();

		// The per sequencer lambdas, the MovieScene listener links, the transaction bindings and the rig
		// subscriptions all hold raw this, so they must not outlive the mode.
		for (FSequencerEntry& Entry : SequencerEntries)
		{
			UnbindSequencerEntry(Entry);
		}
		SequencerEntries.Reset();
		ControlRigPoseListener.RemoveSubscriptions(nullptr);
		UnbindTransactionDelegates();

		NotifyActiveSectionChanged(nullptr, nullptr, nullptr);
		SelectedSection.Reset();
		SelectedSequencer.Reset();
		AutoGenerateDirty.Reset();

		FEdMode::Exit();
	}

	bool FAnimGenOfflineGeneratorEdMode::UsesTransformWidget() const
	{
		return ResolveSelectedTransformKeyframe() != nullptr;
	}

	bool FAnimGenOfflineGeneratorEdMode::UsesTransformWidget(UE::Widget::EWidgetMode CheckMode) const
	{
		if (ResolveSelectedTransformKeyframe() == nullptr)
		{
			return false;
		}
		return CheckMode == UE::Widget::WM_Translate || CheckMode == UE::Widget::WM_Rotate ||
			CheckMode == UE::Widget::WM_TranslateRotateZ;
	}

	bool FAnimGenOfflineGeneratorEdMode::ShouldDrawWidget() const
	{
		return ResolveSelectedTransformKeyframe() != nullptr;
	}

	FVector FAnimGenOfflineGeneratorEdMode::GetWidgetLocation() const
	{
		if (const FAnimGenOfflineTargetTransformKeyframe* Keyframe = ResolveSelectedTransformKeyframe())
		{
			return Keyframe->Transform.GetLocation();
		}
		return FEdMode::GetWidgetLocation();
	}

	bool FAnimGenOfflineGeneratorEdMode::GetCustomDrawingCoordinateSystem(FMatrix& InMatrix, void* InData)
	{
		if (const FAnimGenOfflineTargetTransformKeyframe* Keyframe = ResolveSelectedTransformKeyframe())
		{
			// The marker is a 2D position plus yaw constraint, so the gizmo aligns to the yaw alone.
			InMatrix = FRotationMatrix(FRotator(0.0, Keyframe->Transform.GetRotation().Rotator().Yaw, 0.0));
			return true;
		}
		return FEdMode::GetCustomDrawingCoordinateSystem(InMatrix, InData);
	}

	bool FAnimGenOfflineGeneratorEdMode::GetCustomInputCoordinateSystem(FMatrix& InMatrix, void* InData)
	{
		return GetCustomDrawingCoordinateSystem(InMatrix, InData);
	}

	EAxisList::Type FAnimGenOfflineGeneratorEdMode::GetWidgetAxisToDraw(UE::Widget::EWidgetMode InWidgetMode) const
	{
		if (ResolveSelectedTransformKeyframe() != nullptr)
		{
			if (InWidgetMode == UE::Widget::WM_Translate)
			{
				return EAxisList::XY;
			}
			if (InWidgetMode == UE::Widget::WM_Rotate)
			{
				return EAxisList::Z;
			}
			if (InWidgetMode == UE::Widget::WM_TranslateRotateZ)
			{
				return EAxisList::All;
			}
			return EAxisList::None;
		}
		return FEdMode::GetWidgetAxisToDraw(InWidgetMode);
	}

	bool FAnimGenOfflineGeneratorEdMode::HandleClick(FEditorViewportClient* InViewportClient, HHitProxy* HitProxy, const FViewportClick& Click)
	{
		// The level viewport only summons its context menu when every mode declines the click, so the
		// marker and ghost interactions below must claim left clicks alone.
		const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
		if (UserState && UserState->IsDrawingEnabled() && HitProxy && Click.GetKey() == EKeys::LeftMouseButton)
		{
			if (HAnimGenTargetTransformProxy* TransformProxy = HitProxyCast<HAnimGenTargetTransformProxy>(HitProxy))
			{
				if (UAnimGenOfflineGeneratorSection* ProxySection = TransformProxy->Section.Get())
				{
					SelectTransformMarker(ProxySection, TransformProxy->KeyTick, /*bFromTimeline*/ false);
					if (InViewportClient)
					{
						InViewportClient->Invalidate();
					}
					return true;
				}
			}
			if (HAnimGenTargetPoseProxy* PoseProxy = HitProxyCast<HAnimGenTargetPoseProxy>(HitProxy))
			{
				if (UAnimGenOfflineGeneratorSection* ProxySection = PoseProxy->Section.Get())
				{
					const TWeakPtr<ISequencer> Sequencer = FindSequencerForSection(ProxySection);
					// A ghost click always re-snaps, so the stored pose is recoverable after a generation reset
					// the rig deltas. Posing goes through Control Rig controls, so the marker gizmo lets go here.
					ClearTransformMarkerSelection();
					EnterTargetPoseEditState(ProxySection, PoseProxy->KeyTick, Sequencer,
						/*bForceResnap*/ true, /*bFromTimelineSelection*/ false);
					if (const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin())
					{
						UAnimGenOfflinePoseGenerator* Generator = ProxySection->GetPoseGenerator();
						const FAnimGenOfflineTargetPoseKeyframe* Keyframe = FindPoseKeyframeForTick(*ProxySection, PoseProxy->KeyTick);
						FMovieSceneAudioTriggerChannel* TargetChannel = nullptr;
						if (Generator && Keyframe)
						{
							if (PoseProxy->Effector != EAnimGenOfflineEffector::None)
							{
								TargetChannel = Generator->GetEffectorTargetChannel(PoseProxy->Effector);
							}
							else if (Keyframe->bIsFullBodyTarget)
							{
								TargetChannel = Generator->GetTargetPoseChannel();
							}
							else if (Keyframe->Effectors != EAnimGenOfflineEffector::None && FMath::IsPowerOfTwo(static_cast<uint8>(Keyframe->Effectors)))
							{
								TargetChannel = Generator->GetEffectorTargetChannel(Keyframe->Effectors);
							}
						}
						if (TargetChannel)
						{
							FMovieSceneChannelProxy& ChannelProxy = ProxySection->GetChannelProxy();
							const int32 ChannelIndex = ChannelProxy.FindIndex(FMovieSceneAudioTriggerChannel::StaticStruct()->GetFName(), TargetChannel);
							if (ChannelIndex != INDEX_NONE)
							{
								const FMovieSceneChannelHandle ChannelHandle = ChannelProxy.MakeHandle<FMovieSceneAudioTriggerChannel>(ChannelIndex);
								const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = SequencerPtr->GetViewModel();
								const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = ViewModel ? ViewModel->GetSelection() : nullptr;
								if (Selection)
								{
									const UE::Sequencer::FSelectionEventSuppressor EventSuppressor = Selection->SuppressEvents();
									Selection->Empty();
									SequencerPtr->SelectByChannels(ProxySection, MakeArrayView(&ChannelHandle, 1), false, true);
								}
							}
						}
					}
					return true;
				}
			}
		}

		// Any other click drops the marker so the widget disappears. The pose edit state stays, the user
		// clicks Control Rig controls while posing and those clicks must not end the edit.
		if (SelectedTransformKeyTick.IsSet())
		{
			ClearTransformMarkerSelection();
		}
		return FEdMode::HandleClick(InViewportClient, HitProxy, Click);
	}

	bool FAnimGenOfflineGeneratorEdMode::InputDelta(FEditorViewportClient* InViewportClient, FViewport* InViewport, FVector& InDrag, FRotator& InRot, FVector& InScale)
	{
		if (!bTrackingMarkerDrag || !InViewportClient || InViewportClient->GetCurrentWidgetAxis() == EAxisList::None)
		{
			return false;
		}

		if (const FAnimGenOfflineTargetTransformKeyframe* Keyframe = ResolveSelectedTransformKeyframe())
		{
			UAnimGenOfflineGeneratorSection* Section = SelectedTransformSection.Get();
			if (Section == nullptr)
			{
				return false;
			}

			// The marker is a 2D position plus yaw constraint, so vertical drags and off-yaw rotation
			// deltas are ignored and the stored height is kept.
			const FVector DragDelta(InDrag.X, InDrag.Y, 0.0);
			const double YawDelta = InRot.Yaw;
			if (DragDelta.IsNearlyZero() && FMath::IsNearlyZero(YawDelta))
			{
				return true;
			}

			// The transaction opens on the first real delta and EndMarkerDrag closes it, so one drag
			// gesture lands as one undo entry and the auto-generate stays held until mouse release.
			if (!bMarkerDragMadeChange)
			{
				if (GEditor == nullptr)
				{
					return false;
				}
				bMarkerDragMadeChange = true;
				GEditor->BeginTransaction(LOCTEXT("MoveTargetTransform_Transaction", "Move Target Transform"));
				Section->SetFlags(RF_Transactional);
				Section->Modify();
			}

			FTransform NewTransform = Keyframe->Transform;
			NewTransform.AddToTranslation(DragDelta);
			NewTransform.SetRotation(FRotator(0.0, YawDelta, 0.0).Quaternion() * NewTransform.GetRotation());
			Section->SetTargetTransformKeyframe(Keyframe->KeyTick, NewTransform);
			return true;
		}
		return false;
	}

	bool FAnimGenOfflineGeneratorEdMode::StartTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
	{
		return BeginMarkerDrag();
	}

	bool FAnimGenOfflineGeneratorEdMode::EndTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
	{
		return EndMarkerDrag(InViewportClient);
	}

	bool FAnimGenOfflineGeneratorEdMode::BeginTransform(const FGizmoState& InState)
	{
		return BeginMarkerDrag();
	}

	bool FAnimGenOfflineGeneratorEdMode::EndTransform(const FGizmoState& InState)
	{
		return EndMarkerDrag(Owner ? Owner->GetFocusedViewportClient() : nullptr);
	}

	bool FAnimGenOfflineGeneratorEdMode::BeginMarkerDrag()
	{
		if (ResolveSelectedTransformKeyframe() == nullptr)
		{
			return false;
		}
		bTrackingMarkerDrag = true;
		bMarkerDragMadeChange = false;
		return true;
	}

	bool FAnimGenOfflineGeneratorEdMode::EndMarkerDrag(FEditorViewportClient* InViewportClient)
	{
		if (!bTrackingMarkerDrag)
		{
			return false;
		}
		bTrackingMarkerDrag = false;

		if (!bMarkerDragMadeChange)
		{
			return true;
		}
		bMarkerDragMadeChange = false;
		if (GEditor)
		{
			GEditor->EndTransaction();
		}

		// One notification at drag end refreshes the preview, the closed transaction is what arms the
		// debounced auto-generate. The dragged section resolves its own sequencer, it need not be selected.
		UAnimGenOfflineGeneratorSection* DraggedSection = SelectedTransformSection.Get();
		const TWeakPtr<ISequencer> DraggedSequencer = FindSequencerForSection(DraggedSection);
		if (const TSharedPtr<ISequencer> SequencerPtr = DraggedSequencer.Pin())
		{
			SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}

		// Refresh hit proxies so the marker is clickable at its new location right away.
		if (InViewportClient)
		{
			InViewportClient->Invalidate(/*bInvalidateChildViews*/ false, /*bInvalidateHitProxies*/ true);
		}
		return true;
	}

	void FAnimGenOfflineGeneratorEdMode::SelectTransformMarker(UAnimGenOfflineGeneratorSection* Section, FFrameNumber KeyTick, bool bFromTimeline)
	{
		if (SelectedTransformSection.Get() == Section && SelectedTransformKeyTick.IsSet() && SelectedTransformKeyTick.GetValue() == KeyTick)
		{
			bTransformSelectionFromTimeline = bFromTimeline;
			return;
		}

		SelectedTransformSection = Section;
		SelectedTransformKeyTick = KeyTick;
		bTransformSelectionFromTimeline = bFromTimeline;
		EnsureWidgetPriority();
	}

	void FAnimGenOfflineGeneratorEdMode::ClearTransformMarkerSelection()
	{
		SelectedTransformSection = nullptr;
		SelectedTransformKeyTick.Reset();
		bTransformSelectionFromTimeline = false;
	}

	const FAnimGenOfflineTargetTransformKeyframe* FAnimGenOfflineGeneratorEdMode::ResolveSelectedTransformKeyframe() const
	{
		const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
		if (UserState == nullptr || !UserState->ShouldDrawTargetTransforms())
		{
			return nullptr;
		}

		const UAnimGenOfflineGeneratorSection* Section = SelectedTransformSection.Get();
		if (Section == nullptr || !SelectedTransformKeyTick.IsSet())
		{
			return nullptr;
		}
		return Section->FindTargetTransformKeyframe(SelectedTransformKeyTick.GetValue());
	}

	void FAnimGenOfflineGeneratorEdMode::EnsureWidgetPriority()
	{
		if (Owner == nullptr)
		{
			return;
		}
		const TGuardValue<bool> Guard(bReorderingSelf, true);

		// Deactivate parks the mode on the pending list and the immediate Activate re-appends it without
		// running Exit or Enter, which only fire from the mode manager's tick.
		Owner->DeactivateMode(EM_AnimGenOfflineGenerator);
		Owner->ActivateMode(EM_AnimGenOfflineGenerator);
	}

	void FAnimGenOfflineGeneratorEdMode::EnterTargetPoseEditState(UAnimGenOfflineGeneratorSection* Section, FFrameNumber KeyTick,
	                                                              TWeakPtr<ISequencer> InSequencer, bool bForceResnap,
	                                                              bool bFromTimelineSelection)
	{
		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		if (Section == nullptr || !SequencerPtr)
		{
			return;
		}

		FFrameNumber GridTick;
		FFrameNumber MergedKeyTick;
		if (!FindTargetPoseKeyForTick(*SequencerPtr, *Section, KeyTick, GridTick, MergedKeyTick))
		{
			return;
		}

		if (!bForceResnap && PoseEditState.bActive && PoseEditState.Section.Get() == Section &&
			PoseEditState.MergedKeyTick == MergedKeyTick)
		{
			// A timeline key selection of the already edited key upgrades the edit's origin, so deselecting
			// that key exits the edit as usual.
			PoseEditState.bFromTimelineSelection |= bFromTimelineSelection;
			return;
		}

		const FAnimGenOfflineTargetPoseKeyframe* Keyframe = FindPoseKeyframeForTick(*Section, MergedKeyTick);
		if (Keyframe == nullptr)
		{
			return;
		}

		if (FAnimGenOfflineControlRigAuthoring::FindTrack(*SequencerPtr, Section->GetBindingGuid()))
		{
			if (!bFromTimelineSelection)
			{
				FAnimGenOfflineControlRigAuthoring::SetEditing(*SequencerPtr, Section->GetBindingGuid(), true);
			}
			SequencerPtr->SetLocalTimeDirectly(GridTick);
			PoseEditState.Section = Section;
			PoseEditState.KeyTick = KeyTick;
			PoseEditState.MergedKeyTick = MergedKeyTick;
			PoseEditState.GridTick = GridTick;
			PoseEditState.bActive = FAnimGenOfflineControlRigAuthoring::IsEditing(*SequencerPtr, Section->GetBindingGuid());
			PoseEditState.bFromTimelineSelection = bFromTimelineSelection;
			return;
		}

		// The snap keys the rig but changes no stored data, so suppress the auto-generate across the
		// transaction and shield the pose listener from the rig evaluations the scrub and the snap trigger.
		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager)
		{
			Manager->PushAutoGenerateSuppression();
		}
		{
			const TGuardValue<bool> SnapGuard(bApplyingPoseSnap, true);
			const FScopedTransaction Transaction(LOCTEXT("EditTargetPose_Transaction", "Edit Target Pose"));

			// The additive control values are computed against the rig's backwards-solve state at the key
			// frame, so evaluate there before the snap writes the controls.
			SequencerPtr->SetGlobalTime(GridTick);
			SequencerPtr->ForceEvaluate();

			if (!FAnimGenOfflineEditorHelpers::SnapLayeredControlRigToStoredPose(*SequencerPtr, *Section, *Keyframe, GridTick))
			{
				UE_LOGFMT(LogAnimGenOffline, Warning,
					"EnterTargetPoseEditState() - The stored pose could not be snapped onto the layered Control Rig (non-FK rig or skeleton mismatch), editing starts from the current pose instead.");
			}

			SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			SequencerPtr->ForceEvaluate();
		}
		if (Manager)
		{
			Manager->PopAutoGenerateSuppression();
		}

		PoseEditState.Section = Section;
		PoseEditState.KeyTick = KeyTick;
		PoseEditState.MergedKeyTick = MergedKeyTick;
		PoseEditState.GridTick = GridTick;
		PoseEditState.bActive = true;
		PoseEditState.bFromTimelineSelection = bFromTimelineSelection;
	}

	void FAnimGenOfflineGeneratorEdMode::ExitTargetPoseEditState()
	{
		PoseEditState.Section = nullptr;
		PoseEditState.bActive = false;
		PoseEditState.bFromTimelineSelection = false;
	}

	FAnimGenOfflineGeneratorEdMode::FAnimGenOfflineGeneratorEdMode()
		: ControlRigPoseListener(*this)
	{
	}

	FAnimGenOfflineGeneratorEdMode::~FAnimGenOfflineGeneratorEdMode()
	{
		for (FSequencerEntry& Entry : SequencerEntries)
		{
			UnbindSequencerEntry(Entry);
		}
		SequencerEntries.Reset();
		UnbindTransactionDelegates();
	}

	void FAnimGenOfflineGeneratorEdMode::UnbindTransactionDelegates()
	{
		if (ObjectTransactedHandle.IsValid())
		{
			FCoreUObjectDelegates::OnObjectTransacted.Remove(ObjectTransactedHandle);
			ObjectTransactedHandle.Reset();
		}
		if (PostUndoRedoHandle.IsValid())
		{
			FEditorDelegates::PostUndoRedo.Remove(PostUndoRedoHandle);
			PostUndoRedoHandle.Reset();
		}
	}

	void FAnimGenOfflineGeneratorEdMode::UnbindSequencerEntry(FSequencerEntry& Entry) const
	{
		// Unlink before the sequencer liveness check, so entries whose sequencer already died still drop
		// their MovieScene listener. The node unlinks itself on destruction.
		Entry.SignedObjectHandlerLink.Reset();
		Entry.SequenceDataHandlerLink.Reset();
		Entry.LinkedMovieScene.Reset();
		Entry.RemovedSplines.Reset();
		Entry.SplineAttachStarts.Reset();

		const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin();
		if (!EntrySequencer)
		{
			return;
		}

		if (Entry.SelectionChangedHandle.IsValid())
		{
			if (const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = EntrySequencer->GetViewModel())
			{
				if (const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = ViewModel->GetSelection())
				{
					Selection->OnChanged.Remove(Entry.SelectionChangedHandle);
				}
			}
		}
		if (Entry.MovieSceneChangedHandle.IsValid())
		{
			EntrySequencer->OnMovieSceneDataChanged().Remove(Entry.MovieSceneChangedHandle);
		}
		if (Entry.ChannelChangedHandle.IsValid())
		{
			EntrySequencer->OnChannelChangedWithTime().Remove(Entry.ChannelChangedHandle);
		}
		if (Entry.ActivateSequenceHandle.IsValid())
		{
			EntrySequencer->OnActivateSequence().Remove(Entry.ActivateSequenceHandle);
		}
	}

	void FAnimGenOfflineGeneratorEdMode::AddSequencer(TWeakPtr<ISequencer> InSequencer)
	{
		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		if (!SequencerPtr)
		{
			return;
		}

		const ISequencer* RawSequencer = SequencerPtr.Get();
		const bool bAlreadyTracked = SequencerEntries.ContainsByPredicate(
			[RawSequencer](const FSequencerEntry& Entry)
				{
					return Entry.Sequencer.Pin().Get() == RawSequencer;
				});
		if (bAlreadyTracked)
		{
			return;
		}

		FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		if (Manager != nullptr)
		{
			Manager->PushAutoGenerateSuppression();
		}
		ON_SCOPE_EXIT
			{
				if (Manager != nullptr)
				{
					Manager->PopAutoGenerateSuppression();
				}
			};

		FSequencerEntry NewEntry;
		NewEntry.Sequencer = InSequencer;
		// Bind to FSequencerSelection::OnChanged (not the section delegate) so we stay active when keys
		// or channels are selected. The lambda closes over the sequencer to query selection state.
		const TWeakPtr<ISequencer> WeakSequencer = InSequencer;
		if (const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = SequencerPtr->GetViewModel())
		{
			if (const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = ViewModel->GetSelection())
			{
				NewEntry.SelectionChangedHandle = Selection->OnChanged.AddLambda(
					[this, WeakSequencer]()
						{
							OnSequencerSelectionChanged(WeakSequencer);
						});
			}
		}

		// Drive the target-pose live preview off MovieScene edits: any change dirties the preview so the
		// next Render resamples the selected section's keys.
		NewEntry.MovieSceneChangedHandle = SequencerPtr->OnMovieSceneDataChanged().AddLambda(
			[this, WeakSequencer](EMovieSceneDataChangeType)
				{
					OnMovieSceneDataChanged(WeakSequencer);
				});

		// Curve Editor edits commit without transacting the section, so this is their only commit signal.
		// Track-area edits fire both this and OnObjectTransacted; the arming queue coalesces per section.
		NewEntry.ChannelChangedHandle = SequencerPtr->OnChannelChangedWithTime().AddLambda(
			[this, WeakSequencer](const TArray<FFrameNumber>& Frames, const FMovieSceneChannelMetaData* MetaData,
				UMovieSceneSection* Section)
				{
					OnSequencerChannelChanged(WeakSequencer, Frames, MetaData, Section);
				});

		// Undo of a Curve Editor edit restores channel data without a transaction record either, so
		// listen on the focused MovieScene's signed-object events and follow the focus as it changes.
		NewEntry.ActivateSequenceHandle = SequencerPtr->OnActivateSequence().AddLambda(
			[this, WeakSequencer](FMovieSceneSequenceIDRef)
				{
					OnSequencerActivatedSequence(WeakSequencer);
				});
		LinkSignedObjectHandler(NewEntry);
		SequencerEntries.Add(MoveTemp(NewEntry));

		// Bind object transactions once while any sequencer is tracked. This catches scene edits the
		// sequencer does not report, such as actor moves and spline point or setting changes.
		if (!ObjectTransactedHandle.IsValid())
		{
			ObjectTransactedHandle = FCoreUObjectDelegates::OnObjectTransacted.AddRaw(this, &FAnimGenOfflineGeneratorEdMode::OnObjectTransacted);
		}
		if (!PostUndoRedoHandle.IsValid())
		{
			PostUndoRedoHandle = FEditorDelegates::PostUndoRedo.AddRaw(this, &FAnimGenOfflineGeneratorEdMode::OnPostUndoRedo);
		}

		// Subscribing also primes the rig-key snapshots, so pre-existing rig keys never author late.
		ControlRigPoseListener.RefreshSubscriptions(InSequencer);

		// Validate the newly tracked sequencer's sections against their bound meshes, so a mesh swapped
		// while the sequence was closed is picked up when it opens.
		bRetargetCheckPending = true;

	}

	void FAnimGenOfflineGeneratorEdMode::RemoveSequencer(TWeakPtr<ISequencer> InSequencer)
	{
		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		const ISequencer* RawSequencer = SequencerPtr.Get();

		// A null sequencer tells RemoveSubscriptions to drop every subscription, so an expired pin must
		// not reach it. The entry loop below still cleans up the stale entries.
		if (RawSequencer != nullptr)
		{
			ControlRigPoseListener.RemoveSubscriptions(RawSequencer);
		}

		for (int32 EntryIndex = SequencerEntries.Num() - 1; EntryIndex >= 0; --EntryIndex)
		{
			FSequencerEntry& Entry = SequencerEntries[EntryIndex];
			const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin();

			// Drop matching entries and any whose Sequencer has already gone stale.
			if (!EntrySequencer || EntrySequencer.Get() == RawSequencer)
			{
				UnbindSequencerEntry(Entry);
				SequencerEntries.RemoveAt(EntryIndex);
			}
		}

		// The marker selection and pose edit state keep the gizmo interactive on their own, so drop them
		// once their section has no tracked sequencer left, or an invisible gizmo would edit the closed sequence.
		if (!FindSequencerForSection(SelectedTransformSection.Get()).IsValid())
		{
			ClearTransformMarkerSelection();
		}
		if (PoseEditState.bActive && !FindSequencerForSection(PoseEditState.Section.Get()).IsValid())
		{
			ExitTargetPoseEditState();
		}

		// Clear selection if the section's outer movie scene is no longer reachable from any tracked sequencer.
		if (!FindSequencerForSection(SelectedSection.Get()).IsValid())
		{
			NotifyActiveSectionChanged(nullptr, nullptr, nullptr);
			SelectedSection.Reset();
			SelectedSequencer.Reset();
		}

		if (SequencerEntries.IsEmpty())
		{
			UnbindTransactionDelegates();
			AutoGenerateDirty.Reset();
		}
	}

	void FAnimGenOfflineGeneratorEdMode::OnSequencerSelectionChanged(TWeakPtr<ISequencer> InSequencer)
	{
		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		if (!SequencerPtr)
		{
			return;
		}

		// Walk section + key + channel-outliner selection to find an AnimGenOffline section anywhere
		// in the current selection. Returns nullptr when nothing relevant is selected.
		UAnimGenOfflineGeneratorSection* FoundSection = FindAnimGenSectionInSelection(*SequencerPtr);

		// Key selection drives the marker and pose edit state before the section early-out below, since
		// selecting a different key of the same section must be seen too.
		ResolveSelectedTargetKeys(*SequencerPtr, InSequencer);

		// Skip the notify path if the resolved section is unchanged. OnChanged fires for every selection
		// mutation, so this guard avoids redundant subscribe/unsubscribe churn on the editor side.
		if (SelectedSection.Get() == FoundSection)
		{
			return;
		}

		SelectedSection = FoundSection;
		SelectedSequencer = FoundSection ? InSequencer : TWeakPtr<ISequencer>();

		// Notify the pose-generator editor of the new selection so it can drive per-section state
		// such as live preview. Passes nullptr/empty when no AnimGenOffline section is selected.
		UAnimGenOfflinePoseGeneratorEditor* NewEditor = GetEditorForSection(FoundSection);
		NotifyActiveSectionChanged(NewEditor, FoundSection, SelectedSequencer);
	}

	void FAnimGenOfflineGeneratorEdMode::ResolveSelectedTargetKeys(ISequencer& Sequencer, TWeakPtr<ISequencer> InSequencer)
	{
		using namespace UE::Sequencer;

		const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer.GetViewModel();
		const TSharedPtr<FSequencerSelection> Selection = ViewModel ? ViewModel->GetSelection() : nullptr;
		if (!Selection)
		{
			return;
		}

		UAnimGenOfflineGeneratorSection* TransformKeySection = nullptr;
		TOptional<FFrameNumber> TransformKeyTick;
		UAnimGenOfflineGeneratorSection* PoseKeySection = nullptr;
		TOptional<FFrameNumber> PoseKeyTick;

		for (const FKeyHandle& Key : Selection->KeySelection)
		{
			const TViewModelPtr<FChannelModel> ChannelModel = Selection->KeySelection.GetModelForKey(Key);
			if (!ChannelModel)
			{
				continue;
			}
			UAnimGenOfflineGeneratorSection* AnimGenSection = Cast<UAnimGenOfflineGeneratorSection>(ChannelModel->GetSection());
			FMovieSceneChannel* Channel = ChannelModel->GetChannel();
			UAnimGenOfflinePoseGenerator* Generator = AnimGenSection ? AnimGenSection->GetPoseGenerator() : nullptr;
			if (!Channel || !Generator)
			{
				continue;
			}

			// A stale handle leaves the frame untouched, which would otherwise select a phantom key at
			// the sentinel time.
			FFrameNumber KeyTime;
			KeyTime.Value = TNumericLimits<int32>::Lowest();
			Channel->GetKeyTime(Key, KeyTime);
			if (KeyTime.Value == TNumericLimits<int32>::Lowest())
			{
				continue;
			}

			// Match the model's channel pointer against the generator's own channels. Both sides are
			// resolved at this instant, so the dynamic channel proxy's re-instancing cannot desync them.
			if (Channel == Generator->GetTargetTransformChannel())
			{
				if (!TransformKeyTick.IsSet())
				{
					TransformKeySection = AnimGenSection;
					TransformKeyTick = KeyTime;
				}
				continue;
			}

			bool bIsPoseKey = Channel == Generator->GetTargetPoseChannel();
			if (!bIsPoseKey)
			{
				for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
				{
					if (Channel == Generator->GetEffectorTargetChannel(Effector))
					{
						bIsPoseKey = true;
						break;
					}
				}
			}
			if (bIsPoseKey && !PoseKeyTick.IsSet())
			{
				PoseKeySection = AnimGenSection;
				PoseKeyTick = KeyTime;
			}
		}

		// A selected transform key selects the marker. Deselecting clears only a timeline-origin selection
		// owned by this sequencer, a viewport click persists until the user clicks elsewhere.
		if (TransformKeyTick.IsSet())
		{
			SelectTransformMarker(TransformKeySection, TransformKeyTick.GetValue(), /*bFromTimeline*/ true);
		}
		else if (bTransformSelectionFromTimeline && SelectedTransformKeyTick.IsSet() &&
		         FindSequencerForSection(SelectedTransformSection.Get()).HasSameObject(&Sequencer))
		{
			ClearTransformMarkerSelection();
		}

		// A selected pose or effector key enters the edit state for its merged keyframe. Deselecting exits
		// only a timeline-entered edit owned by this sequencer, so ghost-click edits survive while posing.
		if (PoseKeyTick.IsSet())
		{
			EnterTargetPoseEditState(PoseKeySection, PoseKeyTick.GetValue(), InSequencer, /*bForceResnap*/ false,
				/*bFromTimelineSelection*/ true);
		}
		else if (PoseEditState.bActive && PoseEditState.bFromTimelineSelection &&
		         FindSequencerForSection(PoseEditState.Section.Get()).HasSameObject(&Sequencer))
		{
			ExitTargetPoseEditState();
		}
	}

	void FAnimGenOfflineGeneratorEdMode::OnMovieSceneDataChanged(TWeakPtr<ISequencer> InSequencer)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_OnMovieSceneDataChanged);

		// Sequencer notifies inside the transaction of its own delete, so the placements of a removed spline undo with it.
		for (FSequencerEntry& Entry : SequencerEntries)
		{
			if (Entry.Sequencer == InSequencer)
			{
				ApplyRemovedSplinePlacements(Entry);
				RefreshSplineAttachStarts(Entry);
			}
		}

		if (FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation())
		{
			ControlRigPoseListener.RefreshSubscriptions(InSequencer);
			ControlRigPoseListener.AuthorTargetPoseKeysForNewControlRigKeys(InSequencer);
			return;
		}

		if (!bSamplingTargetPose && GUndo != nullptr)
		{
			const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
			if (SequencerPtr)
			{
				TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
				FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*SequencerPtr, GeneratorSections);
				for (UAnimGenOfflineGeneratorSection* GeneratorSection : GeneratorSections)
				{
					if (GeneratorSection)
					{
						KeyControlRigPinsForNewTargetKeys(*SequencerPtr, *GeneratorSection, {});
					}
				}
			}
		}

		MarkPreviewDirtyForEdit();

		if (!bSamplingTargetPose)
		{
			// Track and rig changes land here too, so keep the Control Rig subscriptions in sync. The
			// diff-based refresh also recovers from rig re-instancing after a recompile.
			ControlRigPoseListener.RefreshSubscriptions(InSequencer);
		}

		// Keys added directly on a rig track (add-key button, paste) notify here inside the user's open
		// transaction, so the paired key undoes with them. Sampling passes only refresh the snapshots.
		ControlRigPoseListener.AuthorTargetPoseKeysForNewControlRigKeys(InSequencer);

		// Auto-generate is armed by OnObjectTransacted, OnSequencerChannelChanged and OnModifiedIndirectly
		// instead, which know the edited object and can map it to the sections it affects. This
		// notification carries no object, so arming here would regenerate every section on any edit.
	}

	void FAnimGenOfflineGeneratorEdMode::OnPostUndoRedo()
	{
		for (FSequencerEntry& Entry : SequencerEntries)
		{
			const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin();
			if (EntrySequencer.IsValid())
			{
				FAnimGenOfflineEditorHelpers::ReleaseStaleCharacterAttachments(*EntrySequencer);
			}
			RefreshSplineAttachStarts(Entry);
		}
	}

	void FAnimGenOfflineGeneratorEdMode::OnObjectTransacted(UObject* Object, const FTransactionObjectEvent& Event)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_OnObjectTransacted);
		if (FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation())
		{
			return;
		}

		if (Object == nullptr)
		{
			return;
		}

		// The pose-snap transaction keys the rig without changing stored constraints, so its finalize
		// must not arm a regenerate that would only reproduce the current animation.
		if (bApplyingPoseSnap)
		{
			return;
		}

		// Interactive edits such as gizmo drags snapshot the transaction on every mouse move. Skip those
		// and arm only on finalized events, so regeneration waits until the edit is committed.
		if (Event.GetEventType() == ETransactionObjectEventType::Snapshot)
		{
			return;
		}

		if (UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(Object);
			RigTrack != nullptr && FAnimGenOfflineControlRigAuthoring::IsManagedTrack(RigTrack))
		{
			const UMovieScene* MovieScene = RigTrack->GetTypedOuter<UMovieScene>();
			if (MovieScene == nullptr)
			{
				return;
			}
			for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
			{
				for (UMovieSceneTrack* Track : Binding.GetTracks())
				{
					if (UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
						GeneratorTrack && GeneratorTrack->AuthoringControlRigTrack == RigTrack)
					{
						++GeneratorTrack->ControlRigModeSerial;
					}
				}
			}
			return;
		}

		// A skeletal mesh component edit is how a character's mesh gets swapped. Flagged before the arming
		// guards below, because the re-bake has to run even for sections that never arm an auto-generate.
		if (Object->IsA<USkeletalMeshComponent>())
		{
			bRetargetCheckPending = true;
		}

		// An edit owned by a generator section (the section itself, its instanced pose generator, or a
		// channel on either) only affects that section. Resolved before the arming guard below, because a
		// retarget setting edit has to be acted on even for sections that never arm an auto-generate.
		UAnimGenOfflineGeneratorSection* OwningSection = ResolveOwningGeneratorSection(Object);
		if (OwningSection != nullptr)
		{
			bRetargetCheckPending = true;
		}

		// Skip self-inflicted transaction storms before classifying: result application and suppressed
		// editor operations only transact plugin-owned objects, and the arming helpers reject them anyway.
		if (!CanArmAutoGenerate())
		{
			return;
		}

		if (OwningSection != nullptr)
		{
			ArmForGeneratorSectionEdit(*OwningSection);
			return;
		}

		// Other sequencer-internal edits (trajectory transform tracks, attach tracks, track edits)
		// transact MovieScene objects whose outer is the MovieScene.
		if (UMovieScene* MovieScene = Object->GetTypedOuter<UMovieScene>())
		{
			ArmForMovieSceneObjectEdit(*Object, *MovieScene);
			return;
		}

		// Otherwise resolve the actor the edited object belongs to. Covers a moved or rescaled actor
		// (the actor itself) and a spline edit (the spline component, whose outer is the spline actor).
		AActor* Actor = Cast<AActor>(Object);
		if (Actor == nullptr)
		{
			Actor = Object->GetTypedOuter<AActor>();
		}
		if (Actor == nullptr)
		{
			return;
		}

		// A Control Rig inside an actor, such as the one a post process Anim Blueprint creates while the character is sampled,
		// holds evaluation state. A read that samples the character must not outdate its animation.
		if (Object->IsA<UControlRig>() || Object->IsInA(UControlRig::StaticClass()))
		{
			return;
		}

		// Regenerate in any tracked sequencer that binds this actor, limited to the sections its
		// binding drives (the character's own sections, or characters attached to an edited spline).
		for (const FSequencerEntry& Entry : SequencerEntries)
		{
			const TSharedPtr<ISequencer> SequencerPtr = Entry.Sequencer.Pin();
			const UMovieSceneSequence* Sequence = SequencerPtr.IsValid() ? SequencerPtr->GetFocusedMovieSceneSequence() : nullptr;
			UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			if (MovieScene == nullptr)
			{
				continue;
			}
			const FGuid ActorBinding = FAnimGenOfflineEditorHelpers::GetBindingGuidForActor(*SequencerPtr, Actor);
			if (ActorBinding.IsValid())
			{
				MarkSectionsDirtyForBinding(Entry.Sequencer, *MovieScene, ResolveTopLevelBinding(*MovieScene, ActorBinding),
					/*bTrajectoryDirty*/ true);

				// A moved actor or edited spline relocates the character at the target-pose keys, so the
				// next Render reconciles and retargets the stored poses to the new trajectory.
				bTargetPoseDirty = true;
				bTargetActorTransformsDirty = true;
			}
		}
	}

	void FAnimGenOfflineGeneratorEdMode::OnSequencerChannelChanged(TWeakPtr<ISequencer> InSequencer,
	                                                               const TArray<FFrameNumber>& Frames,
	                                                               const FMovieSceneChannelMetaData* MetaData,
	                                                               UMovieSceneSection* Section)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_OnSequencerChannelChanged);

		// A key edit on a rail track moves where its attachments start, and it does not always notify a data change.
		for (FSequencerEntry& Entry : SequencerEntries)
		{
			if (Entry.Sequencer == InSequencer)
			{
				RefreshSplineAttachStarts(Entry);
			}
		}

		if (FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation())
		{
			return;
		}

		// Sequencer initialization can report a section refresh without identifying an edited channel.
		if (Section == nullptr || (Frames.IsEmpty() && MetaData == nullptr))
		{
			return;
		}

		if (!bSamplingTargetPose && GUndo != nullptr)
		{
			const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
			if (SequencerPtr)
			{
				if (UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(Section))
				{
					KeyControlRigPinsForNewTargetKeys(*SequencerPtr, *GeneratorSection, Frames);
				}
			}
		}

		// Curve Editor edits on a rig track commit through here without a section Modify, so rig keys made
		// there author their pairs now, and the pin keys added above refresh their snapshots the same way.
		ControlRigPoseListener.AuthorTargetPoseKeysForNewControlRigKeys(InSequencer);

		if (!GIsTransacting)
		{
			UMovieSceneControlRigParameterTrack* RigTrack = Section->GetTypedOuter<UMovieSceneControlRigParameterTrack>();
			const TSharedPtr<ISequencer> Sequencer = InSequencer.Pin();
			if (Sequencer && FAnimGenOfflineControlRigAuthoring::IsManagedTrack(RigTrack))
			{
				TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
				TArray<FFrameNumber> GridTicks;
				FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*Sequencer, GeneratorSections);
				for (UAnimGenOfflineGeneratorSection* GeneratorSection : GeneratorSections)
				{
					if (!GeneratorSection || FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, GeneratorSection->GetBindingGuid()) != RigTrack)
					{
						continue;
					}
					GridTicks.Reset();
					const UAnimGenOfflinePoseGenerator* Generator = GeneratorSection->GetPoseGenerator();
					const UMovieScene* MovieScene = GeneratorSection->GetMovieScene();
					if (Generator && MovieScene && GeneratorSection->HasStartFrame() && GeneratorSection->HasEndFrame())
					{
						FAnimGenOfflineHelpers::GenerateFrameNumbers(GeneratorSection->GetRange(),
							Generator->GetModelFrameRate(), MovieScene->GetTickResolution(), GridTicks);
					}
					bool bSectionModified = false;
					for (const FAnimGenOfflineTargetPoseKeyframe& Pose : GeneratorSection->GetTargetPoseData().PoseKeyframes)
					{
						if (Frames.IsEmpty() || (GridTicks.IsValidIndex(Pose.FrameIndex) && Frames.Contains(GridTicks[Pose.FrameIndex])))
						{
							// Snapshot on the first recapture only, a section with no matching key must
							// not land in the transaction buffer.
							if (!bSectionModified)
							{
								bSectionModified = true;
								GeneratorSection->Modify();
							}
							GeneratorSection->MarkTargetPoseTickForRecapture(Pose.KeyTick);
						}
					}
				}
			}
		}

		ClassifyAndArmForSequencerObject(*Section);
	}

	void FAnimGenOfflineGeneratorEdMode::OnSequencerActivatedSequence(TWeakPtr<ISequencer> InSequencer)
	{
		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		const ISequencer* RawSequencer = SequencerPtr.Get();
		if (RawSequencer == nullptr)
		{
			return;
		}

		// AddSequencer guarantees at most one entry per sequencer.
		FSequencerEntry* MatchingEntry = SequencerEntries.FindByPredicate(
			[RawSequencer](const FSequencerEntry& Entry)
				{
					return Entry.Sequencer.Pin().Get() == RawSequencer;
				});
		if (MatchingEntry != nullptr)
		{
			LinkSignedObjectHandler(*MatchingEntry);
		}

	}

	void FAnimGenOfflineGeneratorEdMode::LinkSignedObjectHandler(FSequencerEntry& Entry)
	{
		UMovieScene* MovieScene = GetFocusedMovieScene(Entry.Sequencer);

		// A dead linked MovieScene and a missing focus both resolve to null, so only a live match may
		// early-out. Falling through drops the stale listener node instead of keeping it allocated.
		if (MovieScene && Entry.LinkedMovieScene.Get() == MovieScene)
		{
			return;
		}

		// The node unlinks itself on destruction, so resetting is safe even when the previously linked
		// MovieScene is already gone.
		Entry.SignedObjectHandlerLink.Reset();
		Entry.SequenceDataHandlerLink.Reset();
		Entry.LinkedMovieScene.Reset();
		Entry.RemovedSplines.Reset();
		Entry.SplineAttachStarts.Reset();
		if (MovieScene == nullptr)
		{
			return;
		}

		Entry.SignedObjectHandlerLink = MakeUnique<UE::MovieScene::TNonIntrusiveEventHandler<UE::MovieScene::ISignedObjectEventHandler>>();

		// UMovieScene::EventHandlers (structural sequence events) shadows the signed-object container
		// this listener belongs on, so the base class access has to be spelled out.
		MovieScene->UMovieSceneSignedObject::EventHandlers.Link(*Entry.SignedObjectHandlerLink, this);

		Entry.SequenceDataHandlerLink = MakeUnique<UE::MovieScene::TNonIntrusiveEventHandler<UE::MovieScene::ISequenceDataEventHandler>>();
		MovieScene->EventHandlers.Link(*Entry.SequenceDataHandlerLink, this);
		Entry.LinkedMovieScene = MovieScene;
		RefreshSplineAttachStarts(Entry);
	}

	void FAnimGenOfflineGeneratorEdMode::RefreshSplineAttachStarts(FSequencerEntry& Entry) const
	{
		const UMovieScene* MovieScene = Entry.LinkedMovieScene.Get();
		if (!MovieScene)
		{
			Entry.SplineAttachStarts.Reset();
			return;
		}
		FAnimGenOfflineEditorHelpers::CollectSplineAttachStarts(*MovieScene, Entry.SplineAttachStarts);
	}

	void FAnimGenOfflineGeneratorEdMode::OnBindingRemoved(const FGuid& ObjectBindingID)
	{
		// Undo and redo restore the movie scene as a whole, so only a removal that is being made counts.
		if (GIsTransacting)
		{
			return;
		}

		for (FSequencerEntry& Entry : SequencerEntries)
		{
			const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin();
			const UMovieScene* LinkedMovieScene = Entry.LinkedMovieScene.Get();
			if (!EntrySequencer || !LinkedMovieScene || GetFocusedMovieScene(Entry.Sequencer) != LinkedMovieScene)
			{
				continue;
			}

			FRemovedSpline RemovedSpline;
			RemovedSpline.Binding = ObjectBindingID;
			FAnimGenOfflineEditorHelpers::CollectPlacementsOfRemovedSpline(*EntrySequencer, ObjectBindingID, Entry.SplineAttachStarts,
				RemovedSpline.Placements);
			if (!RemovedSpline.Placements.IsEmpty())
			{
				Entry.RemovedSplines.Add(MoveTemp(RemovedSpline));
			}
		}
	}

	bool FAnimGenOfflineGeneratorEdMode::ApplyRemovedSplinePlacements(FSequencerEntry& Entry)
	{
		if (Entry.RemovedSplines.IsEmpty())
		{
			return false;
		}

		// Taken out first, because applying edits the movie scene and may notify this mode again.
		const TArray<FRemovedSpline> RemovedSplines = MoveTemp(Entry.RemovedSplines);
		Entry.RemovedSplines.Reset();
		const TSharedPtr<ISequencer> EntrySequencer = Entry.Sequencer.Pin();
		if (!EntrySequencer)
		{
			return false;
		}

		const FScopedTransaction Transaction(LOCTEXT("KeepPlacementAfterSplineRemoval", "Keep Character Placement"));
		for (const FRemovedSpline& RemovedSpline : RemovedSplines)
		{
			FAnimGenOfflineEditorHelpers::ApplyPlacementsOfRemovedSpline(*EntrySequencer, RemovedSpline.Binding, RemovedSpline.Placements);
		}
		return true;
	}

	void FAnimGenOfflineGeneratorEdMode::OnModifiedIndirectly(UMovieSceneSignedObject* Origin)
	{
		// Commit-time flushes arrive with GIsTransacting false and are already covered by
		// OnObjectTransacted and OnSequencerChannelChanged, so only undo/redo classifies here.
		if (!GIsTransacting || Origin == nullptr)
		{
			return;
		}
		ClassifyAndArmForSequencerObject(*Origin);
	}

	void FAnimGenOfflineGeneratorEdMode::MarkPreviewDirtyForEdit()
	{
		// A binding rebound to another actor swaps the character mesh without touching any component, so
		// re-check the sections against their bound mesh. The check itself is a comparison per section.
		bRetargetCheckPending = true;

		// Ignore notifications fired by our own sampling pass, otherwise the dirty flag re-arms forever.
		if (!bSamplingTargetPose)
		{
			bTargetPoseDirty = true;
		}
	}

	void FAnimGenOfflineGeneratorEdMode::ReconcilePendingTargetPoses(bool bForce)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ReconcilePendingTargetPoses);
		if (!bTargetPoseDirty || bSamplingTargetPose)
		{
			return;
		}

		const double NowSeconds = FPlatformTime::Seconds();
		const bool bTransactionActive = GEditor != nullptr && GEditor->IsTransactionActive();
		if (!bForce && bTransactionActive && NowSeconds - LastReconcileSeconds < DragReconcileIntervalSeconds)
		{
			bReconcileDeferred = true;
			return;
		}
		LastReconcileSeconds = NowSeconds;
		bReconcileDeferred = false;
		bReconciledInTransaction = bTransactionActive;

		// The reconcile drives the playhead through track muting, which fires data-changed back at us.
		// The sampling guard swallows those so we do not re-arm the dirty flag in a loop.
		bSamplingTargetPose = true;
		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		TArray<FFrameNumber> NewTransformKeyTicks;
		for (const FSequencerEntry& Entry : SequencerEntries)
		{
			const TSharedPtr<ISequencer> SequencerPtr = Entry.Sequencer.Pin();
			if (!SequencerPtr)
			{
				continue;
			}

			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*SequencerPtr, GeneratorSections);
			for (UAnimGenOfflineGeneratorSection* Section : GeneratorSections)
			{
				const UAnimGenOfflinePoseGenerator* PoseGenerator = Section ? Section->GetPoseGenerator() : nullptr;
				if (!PoseGenerator || !PoseGenerator->GetSupportsTargetPoses())
				{
					continue;
				}
				ReconcileTargetPoses(*SequencerPtr, *Section, ETargetSampleMode::Incremental, bTargetActorTransformsDirty);
				ReconcileTargetTransforms(*SequencerPtr, *Section, ETargetSampleMode::Incremental, &NewTransformKeyTicks);

				// A freshly added key selects its marker right away, so the gizmo is up without an extra
				// viewport click. Selected like a viewport click, so it survives later timeline deselects.
				if (NewTransformKeyTicks.Num() > 0)
				{
					SelectTransformMarker(Section, NewTransformKeyTicks.Last(), /*bFromTimeline*/ false);
				}
			}
		}
		bSamplingTargetPose = false;
		bTargetPoseDirty = false;
		bTargetActorTransformsDirty = false;

		// A retarget overlay is only stale once its section's target pose data changed, so an unchanged data serial keeps
		// the overlay and saves the full retarget its rebuild runs.
		for (TPair<TWeakObjectPtr<const UAnimGenOfflineGeneratorSection>, FRetargetDebugDrawScratch>& ScratchPair : RetargetDebugDrawScratchPerSection)
		{
			const UAnimGenOfflineGeneratorSection* Section = ScratchPair.Key.Get();
			if (Section == nullptr)
			{
				continue;
			}
			const uint32 DataSerial = Section->GetTargetPoseDataSerial();
			const uint32* CachedSerial = RetargetDebugPoseDataSerialPerSection.Find(ScratchPair.Key);
			if (CachedSerial == nullptr || *CachedSerial != DataSerial)
			{
				RetargetDebugPoseDataSerialPerSection.Add(ScratchPair.Key, DataSerial);
				ScratchPair.Value.Invalidate();
			}
		}
	}

	void FAnimGenOfflineGeneratorEdMode::ClassifyAndArmForSequencerObject(UObject& Object)
	{
		if (FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation())
		{
			return;
		}

		// Curve Editor commits and undo/redo flushes never broadcast OnMovieSceneDataChanged, so the
		// preview has to be dirtied from here as well.
		MarkPreviewDirtyForEdit();

		if (!CanArmAutoGenerate())
		{
			return;
		}

		if (UAnimGenOfflineGeneratorSection* OwningSection = ResolveOwningGeneratorSection(&Object))
		{
			ArmForGeneratorSectionEdit(*OwningSection);
			return;
		}
		if (UMovieScene* MovieScene = Object.GetTypedOuter<UMovieScene>())
		{
			ArmForMovieSceneObjectEdit(Object, *MovieScene);
		}
	}

	void FAnimGenOfflineGeneratorEdMode::DiscardAutoGenerateForSection(const UAnimGenOfflineGeneratorSection* Section)
	{
		AutoGenerateDirty.RemoveAll([Section](const FAutoGenerateDirtyEntry& Entry)
			{
				return Entry.Section.Get() == Section;
			});
	}

	void FAnimGenOfflineGeneratorEdMode::ArmForGeneratorSectionEdit(UAnimGenOfflineGeneratorSection& OwningSection)
	{
		const UMovieScene* MovieScene = OwningSection.GetTypedOuter<UMovieScene>();
		if (MovieScene == nullptr)
		{
			return;
		}
		for (const FSequencerEntry& Entry : SequencerEntries)
		{
			if (GetFocusedMovieScene(Entry.Sequencer) == MovieScene)
			{
				MarkSectionDirty(&OwningSection, Entry.Sequencer, /*bTrajectoryDirty*/ false);
			}
		}
	}

	void FAnimGenOfflineGeneratorEdMode::ArmForMovieSceneObjectEdit(UObject& Object, UMovieScene& MovieScene)
	{
		// A generator track transacts alongside section moves or row changes on it, while the affected
		// sections transact themselves in the same event. Escalating the track to a binding-wide edit
		// would falsely dirty the character's other generator sections, so it never arms anything here.
		if (Object.IsA<UAnimGenOfflineGeneratorTrack>() ||
			FAnimGenOfflineControlRigAuthoring::IsManagedTrack(Cast<UMovieSceneControlRigParameterTrack>(&Object)))
		{
			return;
		}

		// Map the edit to its object binding so only the character it drives regenerates. Edits that
		// resolve to no binding (root tracks and their sections) can feed any section's sampled
		// inputs, so all of them regenerate. Control Rig edits are pose-only; every other MovieScene
		// edit conservatively counts as a trajectory change so cached actor transforms and trajectory
		// samples get refreshed.
		const bool bTrajectoryDirty = !IsControlRigParameterTrackTransaction(&Object);
		if (bTrajectoryDirty)
		{
			bTargetActorTransformsDirty = true;
		}

		const FGuid EditedBinding = ResolveBindingForMovieSceneObject(MovieScene, &Object);
		for (const FSequencerEntry& Entry : SequencerEntries)
		{
			if (GetFocusedMovieScene(Entry.Sequencer) != &MovieScene)
			{
				continue;
			}
			if (EditedBinding.IsValid())
			{
				MarkSectionsDirtyForBinding(Entry.Sequencer, MovieScene, EditedBinding, bTrajectoryDirty);
			}
			else
			{
				MarkSectionsDirtyForSequencer(Entry.Sequencer);
			}
		}
	}

	bool FAnimGenOfflineGeneratorEdMode::CanArmAutoGenerate() const
	{
		// Skip our own sampling and result-application notifications so we do not regenerate in a loop.
		if (bSamplingTargetPose || FAnimGenOfflineControlRigAuthoring::IsChangingEvaluation())
		{
			return false;
		}

		// Also skip while an editor operation such as Clear Animation transacts section data, since
		// regenerating right after a clear would silently undo it.
		const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
		return Manager == nullptr || (!Manager->IsApplyingResult() && !Manager->IsAutoGenerateSuppressed());
	}

	void FAnimGenOfflineGeneratorEdMode::MarkSectionDirty(UAnimGenOfflineGeneratorSection* Section, TWeakPtr<ISequencer> InSequencer,
	                                                      bool bTrajectoryDirty)
	{
		const FAnimGenOfflineAnimationCacheManager* CacheManager = FAnimGenOfflineModule::GetAnimationCacheManager();
		if (Section == nullptr || !CanArmAutoGenerate() || (CacheManager != nullptr && CacheManager->IsRestorePending(Section)))
		{
			return;
		}

		// Record the outdated state on the section itself, regardless of live update and generation
		// style, so the timeline marks it and the batch generate can skip sections still up to date.
		Section->SetNeedsRegenerate(true);

		const bool bLiveUpdateEnabled = GetDefault<UAnimGenOfflineEditorUserState>()->IsLiveUpdateEnabled();
		if (!bLiveUpdateEnabled || !Section->GetAutoGenerateOnChange())
		{
			return;
		}
		const UAnimGenOfflinePoseGeneratorEditor* Editor = GetEditorForSection(Section);
		if (!Editor || !Editor->SupportsAsyncGeneration())
		{
			return;
		}

		FAutoGenerateDirtyEntry* Existing = AutoGenerateDirty.FindByPredicate(
			[Section](const FAutoGenerateDirtyEntry& Entry)
				{
					return Entry.Section.Get() == Section;
				});
		if (Existing != nullptr)
		{
			// Coalesced edits keep the strongest invalidation, so one trajectory edit in the debounce
			// window still forces a fresh trajectory sample.
			Existing->bTrajectoryDirty |= bTrajectoryDirty;
		}
		else
		{
			AutoGenerateDirty.Add(FAutoGenerateDirtyEntry{Section, InSequencer, bTrajectoryDirty});
		}
		AutoGenerateDirtyTime = FPlatformTime::Seconds();
	}

	void FAnimGenOfflineGeneratorEdMode::RefreshSectionsForStaleRetargets()
	{
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		for (const FSequencerEntry& Entry : SequencerEntries)
		{
			const TSharedPtr<ISequencer> SequencerPtr = Entry.Sequencer.Pin();
			if (!SequencerPtr.IsValid())
			{
				continue;
			}

			// Refills Sections, so the buffer is reused across sequencers rather than reallocated.
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*SequencerPtr, Sections);

			bool bRefreshedAny = false;
			for (UAnimGenOfflineGeneratorSection* Section : Sections)
			{
				if (Section == nullptr)
				{
					continue;
				}
				// Mesh first: its re-bake stamps the IK record, so the legacy-bake check then finds nothing
				// stale rather than redoing the same work. Neither call short-circuits the other.
				bRefreshedAny |= FAnimGenOfflineEditorHelpers::RefreshForCharacterMeshChange(*SequencerPtr, *Section);
				bRefreshedAny |= FAnimGenOfflineEditorHelpers::RefreshForLegacyRetargetBake(*SequencerPtr, *Section);
			}

			if (bRefreshedAny)
			{
				// Poses captured on the previous skeleton no longer describe this one, and the re-baked
				// animation moves the character at the keys, so reconcile both from scratch.
				bTargetPoseDirty = true;
				bTargetActorTransformsDirty = true;

				// Push the rebuilt anim sequences into the preview, the same way a finished generation does.
				SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			}
		}
	}

	void FAnimGenOfflineGeneratorEdMode::MarkSectionsDirtyForBinding(TWeakPtr<ISequencer> InSequencer,
	                                                                 UMovieScene& MovieScene,
	                                                                 const FGuid& EditedBinding,
	                                                                 bool bTrajectoryDirty)
	{
		if (!CanArmAutoGenerate())
		{
			return;
		}

		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		if (!SequencerPtr.IsValid())
		{
			return;
		}

		// A section is affected when it lives on the edited binding, or when its character is attached
		// to it (the trajectory spline rail). Everything else keeps its generated animation.
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*SequencerPtr, Sections);
		for (UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			if (Section == nullptr)
			{
				continue;
			}
			const UMovieSceneTrack* SectionTrack = Section->GetTypedOuter<UMovieSceneTrack>();
			FGuid SectionBinding;
			if (SectionTrack == nullptr || !MovieScene.FindTrackBinding(*SectionTrack, SectionBinding))
			{
				continue;
			}
			SectionBinding = ResolveTopLevelBinding(MovieScene, SectionBinding);
			if (SectionBinding == EditedBinding || IsBindingAttachedTo(MovieScene, SectionBinding, EditedBinding))
			{
				MarkSectionDirty(Section, InSequencer, bTrajectoryDirty);
			}
		}
	}

	void FAnimGenOfflineGeneratorEdMode::MarkSectionsDirtyForSequencer(TWeakPtr<ISequencer> InSequencer)
	{
		if (!CanArmAutoGenerate())
		{
			return;
		}

		const TSharedPtr<ISequencer> SequencerPtr = InSequencer.Pin();
		if (!SequencerPtr.IsValid())
		{
			return;
		}

		// Arm every auto-enabled section that supports background generation. The spline or attach edits
		// that drive a character cannot be mapped to a single section, so all of them resolve here and
		// conservatively count as trajectory changes.
		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*SequencerPtr, Sections);
		for (UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			MarkSectionDirty(Section, InSequencer, /*bTrajectoryDirty*/ true);
		}
	}

	void FAnimGenOfflineGeneratorEdMode::NotifyActiveSectionChanged(UAnimGenOfflinePoseGeneratorEditor* NewEditor,
	                                                                UAnimGenOfflineGeneratorSection* NewSection,
	                                                                TWeakPtr<ISequencer> InSequencer)
	{
		UAnimGenOfflinePoseGeneratorEditor* PreviousEditor = NotifiedPoseGeneratorEditor.Get();

		// Clear the previous editor first (if different) so its subscriptions are torn down before the
		// new editor opens new ones. Avoids a window where two editors subscribe to the same sequencer.
		if (PreviousEditor && PreviousEditor != NewEditor)
		{
			PreviousEditor->OnActiveSectionChanged(nullptr, TWeakPtr<ISequencer>());
		}

		if (NewEditor)
		{
			NewEditor->OnActiveSectionChanged(NewSection, InSequencer);
			NotifiedPoseGeneratorEditor = NewEditor;
		}
		else
		{
			NotifiedPoseGeneratorEditor.Reset();
		}
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
