// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "MovieScene.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MVVM/AnimationMixerLayerModel.h"
#include "MVVM/AnimationMixerTrackModel.h"
#include "MVVM/Extensions/IGeometryExtension.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/Extensions/ISectionDragOwnerExtension.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ViewModelIterators.h"
#include "Tests/AnimMixerSequenceParityFixture.h"
#include "Tests/AutomationCommon.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::MovieScene::Tests::AnimMixerSectionDrop
{
	struct FState
	{
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Track;
		TStrongObjectPtr<UAnimSequence> Animation;
		TStrongObjectPtr<UMovieSceneSection> Dropped;
		TStrongObjectPtr<UMovieSceneSection> Inserted;
		TStrongObjectPtr<UMovieSceneSection> PairFrom;
		TStrongObjectPtr<UMovieSceneSection> PairTo;
		TStrongObjectPtr<UMovieSceneAnimTransitionSectionBase> PairTransition;
		bool bOpened = false;

		~FState()
		{
			if (bOpened)
			{
				ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
			}
			if (Sequence)
			{
				Sequence->ClearFlags(RF_Public | RF_Standalone);
			}
			if (Package)
			{
				Package->SetDirtyFlag(false);
			}
		}
	};

	UE::Sequencer::TViewModelPtr<UE::Sequencer::FAnimationMixerTrackModel> FindTrackModel()
	{
		using namespace UE::Sequencer;
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!Sequencer || !Sequencer->GetViewModel())
		{
			return nullptr;
		}
		const TParentFirstChildIterator<FAnimationMixerTrackModel> TrackModels = Sequencer->GetViewModel()->GetRootModel()->GetDescendantsOfType<FAnimationMixerTrackModel>();
		if (TrackModels)
		{
			return *TrackModels;
		}
		return nullptr;
	}

	TOptional<UE::Sequencer::FVirtualGeometry> LayerRowGeometry(const UE::Sequencer::TViewModelPtr<UE::Sequencer::FAnimationMixerTrackModel>& TrackModel, int32 RowIndex)
	{
		using namespace UE::Sequencer;
		for (const TViewModelPtr<FAnimationMixerLayerModel>& LayerModel : TrackModel->GetChildrenOfType<FAnimationMixerLayerModel>())
		{
			if (LayerModel->GetRowIndex() == RowIndex)
			{
				if (const TViewModelPtr<IGeometryExtension> Geometry = LayerModel.ImplicitCast())
				{
					return Geometry->GetVirtualGeometry();
				}
			}
		}
		return TOptional<FVirtualGeometry>();
	}

	/** Drag Sections with the mouse at VirtualMouseY and release them, through the track's own drag handling. */
	void DropSections(const UE::Sequencer::TViewModelPtr<UE::Sequencer::FAnimationMixerTrackModel>& TrackModel, TArrayView<UMovieSceneSection* const> Sections, double VirtualMouseY)
	{
		using namespace UE::Sequencer;
		const TSet<UMovieSceneSection*> DraggedSections(Sections);
		TArray<FInitialRowIndex> InitialRows;
		for (UMovieSceneSection* Dragged : Sections)
		{
			InitialRows.Add({ Dragged, Dragged->GetRowIndex() });
		}
		UMovieSceneSection* Section = Sections[0];
		FSectionVerticalDragContext Context;
		Context.Section = Section;
		Context.VirtualMousePos = FVector2D(0.0, VirtualMouseY);
		Context.LocalMousePos = FVector2D(1.0, 1.0);
		Context.DraggedSections = &DraggedSections;
		Context.InitialSectionRowIndices = &InitialRows;
		Context.LowestDraggedRow = Section->GetRowIndex();
		Context.HighestDraggedRow = Section->GetRowIndex();

		TrackModel->OnBeginSectionVerticalDrag();
		TrackModel->OnSectionVerticalDrag(Context);
		TrackModel->OnEndSectionVerticalDrag(Context);
	}

	void DropSection(const UE::Sequencer::TViewModelPtr<UE::Sequencer::FAnimationMixerTrackModel>& TrackModel, UMovieSceneSection* Section, double VirtualMouseY)
	{
		DropSections(TrackModel, { Section }, VirtualMouseY);
	}

	bool IsOnLayer(const UMovieSceneAnimationMixerTrack& Track, UMovieSceneSection* Section, int32 LayerIndex)
	{
		const UMovieSceneAnimationMixerLayer* Layer = Track.GetLayer(LayerIndex);
		return Layer && Layer->ContainsSection(Section);
	}
}

/**
 * The track area drop puts a dragged section on the layer it is dropped onto, and a drop above the first layer opens a
 * new layer for it; either way the section's row and its layer agree afterwards.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerTrackModel_DropPutsSectionOnTargetLayer,
	"MovieScene.AnimMixer.TrackModel.DropPutsSectionOnTargetLayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAnimMixerTrackModel_DropPutsSectionOnTargetLayer::RunTest(const FString&)
{
	using namespace UE::MovieScene::Tests::AnimMixerSectionDrop;

	TSharedRef<FState> State = MakeShared<FState>();
	State->Package.Reset(CreatePackage(*FString::Printf(TEXT("/Game/Automation/AnimMixerSectionDrop/%s/Sequence"), *FGuid::NewGuid().ToString())));
	State->Sequence.Reset(NewObject<ULevelSequence>(State->Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
	State->Sequence->Initialize();
	UMovieScene* MovieScene = State->Sequence->GetMovieScene();
	const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer drop test object"), UObject::StaticClass());
	State->Track.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding));
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!Mesh)
	{
		AddError(TEXT("The skeletal cube mesh could not be loaded."));
		return false;
	}
	State->Animation.Reset(UE::MovieScene::Tests::MakeTestAnimSequence(Mesh->GetSkeleton(), 1.0f, 0));

	State->Dropped.Reset(State->Track->AddNewAnimationOnRow(FFrameNumber(0), State->Animation.Get(), 0));
	State->Inserted.Reset(State->Track->AddNewAnimationOnRow(MovieScene->GetTickResolution().AsFrameNumber(10.0), State->Animation.Get(), 0));
	State->Track->AddNewAnimationOnRow(MovieScene->GetTickResolution().AsFrameNumber(20.0), State->Animation.Get(), 1);
	State->PairFrom.Reset(State->Track->AddNewAnimationOnRow(MovieScene->GetTickResolution().AsFrameNumber(30.0), State->Animation.Get(), 0));
	State->PairTo.Reset(State->Track->AddNewAnimationOnRow(MovieScene->GetTickResolution().AsFrameNumber(30.5), State->Animation.Get(), 0));
	State->PairTransition.Reset(State->Track->FindTransitionForPair(State->PairFrom.Get(), State->PairTo.Get()));
	if (!State->PairTransition)
	{
		AddError(TEXT("Overlapping sections on one layer did not get a transition."));
		return false;
	}

	State->bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(State->Sequence.Get());
	if (!State->bOpened)
	{
		AddError(TEXT("The sequence did not open in Sequencer."));
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([State]()
	{
		if (UE::Sequencer::TViewModelPtr<UE::Sequencer::FAnimationMixerTrackModel> TrackModel = FindTrackModel())
		{
			if (UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension> Outliner = TrackModel.ImplicitCast())
			{
				Outliner->SetExpansion(true);
			}
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
	{
		using namespace UE::Sequencer;

		const TViewModelPtr<FAnimationMixerTrackModel> TrackModel = FindTrackModel();
		const TOptional<FVirtualGeometry> SecondLayer = TrackModel ? LayerRowGeometry(TrackModel, 1) : TOptional<FVirtualGeometry>();
		if (!SecondLayer)
		{
			AddError(TEXT("Sequencer shows no row for the second layer."));
			return true;
		}

		// Onto the middle of the second layer's row.
		DropSection(TrackModel, State->Dropped.Get(), (SecondLayer->Top + SecondLayer->NestedBottom) * 0.5);
		UMovieSceneAnimationMixerTrack& Track = *State->Track;
		TestEqual(TEXT("A section dropped onto a layer takes that layer's row"), State->Dropped->GetRowIndex(), 1);
		TestTrue(TEXT("A section dropped onto a layer is on that layer"), IsOnLayer(Track, State->Dropped.Get(), 1));
		TestFalse(TEXT("It leaves the layer it was dragged from"), IsOnLayer(Track, State->Dropped.Get(), 0));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
	{
		using namespace UE::Sequencer;

		const TViewModelPtr<FAnimationMixerTrackModel> TrackModel = FindTrackModel();
		const TOptional<FVirtualGeometry> FirstLayer = TrackModel ? LayerRowGeometry(TrackModel, 0) : TOptional<FVirtualGeometry>();
		if (!FirstLayer)
		{
			AddError(TEXT("Sequencer shows no row for the first layer."));
			return true;
		}

		// Above every layer row, which opens a new layer at the top.
		UMovieSceneAnimationMixerTrack& Track = *State->Track;
		const int32 LayerCountBefore = Track.GetLayers().Num();
		DropSection(TrackModel, State->Inserted.Get(), FirstLayer->Top - 1.0);
		TestEqual(TEXT("A drop above the first layer adds a layer"), Track.GetLayers().Num(), LayerCountBefore + 1);
		TestEqual(TEXT("The section is on the new top row"), State->Inserted->GetRowIndex(), 0);
		TestTrue(TEXT("The section is on the new top layer"), IsOnLayer(Track, State->Inserted.Get(), 0));
		TestEqual(TEXT("The section dropped earlier moved down a row with its layer"), State->Dropped->GetRowIndex(), 2);
		TestTrue(TEXT("The section dropped earlier is still on its layer"), IsOnLayer(Track, State->Dropped.Get(), 2));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
	{
		using namespace UE::Sequencer;

		// The blended pair is on the layer that was first, now second; drop both onto the last layer.
		UMovieSceneAnimationMixerTrack& Track = *State->Track;
		const int32 TargetRow = Track.GetLayers().Num() - 1;
		const TViewModelPtr<FAnimationMixerTrackModel> TrackModel = FindTrackModel();
		const TOptional<FVirtualGeometry> TargetLayer = TrackModel ? LayerRowGeometry(TrackModel, TargetRow) : TOptional<FVirtualGeometry>();
		if (!TargetLayer)
		{
			AddError(TEXT("Sequencer shows no row for the last layer."));
			return true;
		}

		DropSections(TrackModel, { State->PairFrom.Get(), State->PairTo.Get() }, (TargetLayer->Top + TargetLayer->NestedBottom) * 0.5);
		TestTrue(TEXT("Both dragged sections are on the target layer"), IsOnLayer(Track, State->PairFrom.Get(), TargetRow) && IsOnLayer(Track, State->PairTo.Get(), TargetRow));
		TestTrue(TEXT("They still blend through the transition authored before the drag"), Track.FindTransitionForPair(State->PairFrom.Get(), State->PairTo.Get()) == State->PairTransition.Get());
		TestTrue(TEXT("The transition is on the target layer"), IsOnLayer(Track, State->PairTransition.Get(), TargetRow));
		return true;
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
