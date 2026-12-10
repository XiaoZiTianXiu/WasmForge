// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerTrackExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AnyOf.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Decorations/MovieSceneTrackRowDecoration.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "ExtensionLibraries/MovieSceneTrackExtensions.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "Containers/Ticker.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "MovieSceneAnimationMaskDecoration.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneDecorationContainerExtensions.h"
#include "MovieSceneSection.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "SequencerAsyncEvaluation.h"
#include "Tests/AnimMixerSequenceParityFixture.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::MovieSceneAnimMixerScripting::LayerEditingTests
{
	/** Runs Calls inside a script frame and returns each script error it raised, in order. */
	TArray<FString> CaptureErrors(TFunction<void()>&& Calls)
	{
		TArray<FString> Errors;
		const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
			[&Errors](const UObject*, const FFrame&, const FBlueprintExceptionInfo& Info)
			{
				Errors.Add(Info.GetDescription().ToString());
			});
		{
			FScopedClaimScriptException Claim;
			FFrame Frame(GetMutableDefault<UMovieSceneAnimMixerTrackExtensions>(),
				UMovieSceneAnimMixerTrackExtensions::StaticClass()->FindFunctionByName("GetLayers"), nullptr);
			Calls();
		}
		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		return Errors;
	}

	/** A mixer track bound to a possessable in a saved-path sequence, with a one second animation to place. */
	struct FLayerFixture
	{
		FLayerFixture()
		{
			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/AnimMixerLayerEditing/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			Binding = MovieScene->AddPossessable(TEXT("Animation mixer layer test object"), UObject::StaticClass());
			Track.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding));
			if (USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube")))
			{
				Animation.Reset(UE::MovieScene::Tests::MakeTestAnimSequence(Mesh->GetSkeleton(), 1.0f, 0));
			}
			Package->SetDirtyFlag(false);
		}

		~FLayerFixture()
		{
			if (bOpened)
			{
				ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
			}
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		bool IsReady() const
		{
			return Track.IsValid() && Animation.IsValid();
		}

		bool Open()
		{
			bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
			const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
			return bOpened && Sequencer && Sequencer->GetRootMovieSceneSequence() == Sequence.Get();
		}

		/** Adds the animation to a layer at a tick-resolution frame. */
		UMovieSceneSection* AddAnimation(int32 LayerIndex, int32 StartTick = 0) const
		{
			return Track->AddNewAnimationOnRow(FFrameNumber(StartTick), Animation.Get(), LayerIndex);
		}

		int32 LayerIndexOf(const UMovieSceneSection* Section) const
		{
			const TArray<TObjectPtr<UMovieSceneAnimationMixerLayer>>& Layers = Track->GetLayers();
			for (int32 Index = 0; Index < Layers.Num(); ++Index)
			{
				if (Layers[Index] && Layers[Index]->GetSections().Contains(Section))
				{
					return Index;
				}
			}
			return INDEX_NONE;
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Track;
		TStrongObjectPtr<UAnimSequence> Animation;
		FGuid Binding;
		bool bOpened = false;
	};

	/** Swaps GEditor's transaction buffer for a private one so a test can undo only its own steps. */
	struct FScopedTestTransactionBuffer
	{
		FScopedTestTransactionBuffer()
			: Buffer(NewObject<UTransBuffer>(GetTransientPackage()))
			, BufferGuard(GEditor->Trans, InitializeBuffer(Buffer.Get()))
		{
		}

		static UTransactor* InitializeBuffer(UTransBuffer* InBuffer)
		{
			InBuffer->Initialize(1024 * 1024);
			return InBuffer;
		}

		TStrongObjectPtr<UTransBuffer> Buffer;
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard;
	};

	/** Every section's row matches the layer that lists it, and every animation section is on exactly one layer. */
	bool AreLayersConsistent(const UMovieSceneAnimationMixerTrack* Track)
	{
		const TArray<TObjectPtr<UMovieSceneAnimationMixerLayer>>& Layers = Track->GetLayers();
		for (int32 Index = 0; Index < Layers.Num(); ++Index)
		{
			for (const UMovieSceneSection* Section : Layers[Index]->GetSections())
			{
				if (!Section || Section->GetRowIndex() != Index)
				{
					return false;
				}
			}
		}
		for (const UMovieSceneSection* Section : Track->GetAllSections())
		{
			int32 Count = 0;
			for (const UMovieSceneAnimationMixerLayer* Layer : Layers)
			{
				Count += Layer->GetSections().Contains(Section) ? 1 : 0;
			}
			if (Count != 1)
			{
				return false;
			}
		}
		return true;
	}

	/** Outliner node handles of a type, in outliner order. */
	TArray<FLevelSequenceOutlinerNodeHandle> GetNodesOfType(const TCHAR* NodeType)
	{
		TArray<FLevelSequenceOutlinerNodeHandle> Nodes;
		for (const FLevelSequenceOutlinerNodeHandle& Node : GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>()->GetOutlinerNodes())
		{
			if (Node.NodeType == NodeType)
			{
				Nodes.Add(Node);
			}
		}
		return Nodes;
	}

	/** Polls until Result completes or ten seconds pass, then checks it succeeded and runs Check. */
	void WhenComplete(FAutomationTestBase* Test, UAsyncFunctionResult* Result, TFunction<void()>&& Check)
	{
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		FTSTicker::GetCoreTicker().AddTicker(TEXT("AnimMixerLayerEditingTest"), 0.0f,
			[Test, StrongResult = TStrongObjectPtr<UAsyncFunctionResult>(Result), Check = MoveTemp(Check), Deadline](float)
		{
			const bool bTimedOut = FPlatformTime::Seconds() >= Deadline;
			if (!bTimedOut && !StrongResult->bIsComplete)
			{
				return true;
			}
			Test->TestFalse(TEXT("The result completes within ten seconds"), bTimedOut);
			Test->TestTrue(FString::Printf(TEXT("The result succeeds: '%s'"), *StrongResult->Error), StrongResult->Error.IsEmpty());
			Check();
			return false;
		});
	}
}

BEGIN_DEFINE_SPEC(FMovieSceneAnimMixerLayerEditingSpec, "AI.Sequencer.MovieSceneAnimMixerTools.LayerEditing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FMovieSceneAnimMixerLayerEditingSpec)

void FMovieSceneAnimMixerLayerEditingSpec::Define()
{
	using namespace UE::MovieSceneAnimMixerScripting::LayerEditingTests;

	It("moves a layer with its sections, and per-row mute, solo and deactivation follow it", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneSection* Moved = Fixture.AddAnimation(0);
		UMovieSceneSection* Second = Fixture.AddAnimation(1);
		UMovieSceneSection* Third = Fixture.AddAnimation(2);
		UMovieSceneAnimationMixerTrack* Track = Fixture.Track.Get();
		const TArray<TObjectPtr<UMovieSceneAnimationMixerLayer>> Before = Track->GetLayers();
		UMovieSceneTrackRowDecoration* RowState = Track->GetOrCreateDecoration<UMovieSceneTrackRowDecoration>();
		RowState->SetMuted(0, true);
		RowState->SetSoloed(1, true);
		Track->SetRowEvalDisabled(true, 0);

		TStrongObjectPtr<UAsyncFunctionResultVoid> Result(UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(Track, 0, 2));
		TestTrue(FString::Printf(TEXT("No error: '%s'"), *Result->Error), Result->Error.IsEmpty());

		const TArray<TObjectPtr<UMovieSceneAnimationMixerLayer>>& After = Track->GetLayers();
		if (!TestEqual(TEXT("Layer count"), After.Num(), 3))
		{
			return;
		}
		TestEqual(TEXT("Second layer moves to the top"), After[0], Before[1]);
		TestEqual(TEXT("Third layer moves up one"), After[1], Before[2]);
		TestEqual(TEXT("Moved layer lands last"), After[2], Before[0]);
		TestEqual(TEXT("Moved section follows its layer"), Moved->GetRowIndex(), 2);
		TestEqual(TEXT("Second section row"), Second->GetRowIndex(), 0);
		TestEqual(TEXT("Third section row"), Third->GetRowIndex(), 1);
		TestTrue(TEXT("Layers and rows agree"), AreLayersConsistent(Track));
		TestTrue(TEXT("Mute follows the moved layer"), RowState->IsMuted(2));
		TestFalse(TEXT("Mute leaves its old row"), RowState->IsMuted(0));
		TestTrue(TEXT("Solo follows its layer"), RowState->IsSoloed(0));
		TestFalse(TEXT("Solo leaves its old row"), RowState->IsSoloed(1));
		TestTrue(TEXT("Deactivation follows the moved layer"), Track->IsRowEvalDisabled(2, false));
		TestFalse(TEXT("Deactivation leaves its old row"), Track->IsRowEvalDisabled(0, false));
	});

	It("keeps per-row mute, solo, deactivation and metadata with their layers when layers are inserted and removed", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		Fixture.AddAnimation(0);
		Fixture.AddAnimation(1);
		UMovieSceneAnimationMixerTrack* Track = Fixture.Track.Get();
		UMovieSceneAnimMixerTrackExtensions::AddLayer(Track);
		if (!TestEqual(TEXT("Two section layers and an empty one"), Track->GetLayers().Num(), 3))
		{
			return;
		}
		UMovieSceneTrackRowDecoration* RowState = Track->GetOrCreateDecoration<UMovieSceneTrackRowDecoration>();
		RowState->SetMuted(0, true);
		RowState->SetSoloed(1, true);
		Track->SetRowEvalDisabled(true, 1);
		Track->FindOrAddTrackRowMetadata(2);

		TestNotNull(TEXT("Layer inserted at the top"), UMovieSceneAnimMixerTrackExtensions::InsertLayer(Track, 0));
		TestTrue(TEXT("Layers and rows agree after the insert"), AreLayersConsistent(Track));
		TestFalse(TEXT("The new layer is not muted"), RowState->IsMuted(0));
		TestTrue(TEXT("Mute moves down with its layer"), RowState->IsMuted(1));
		TestTrue(TEXT("Solo moves down with its layer"), RowState->IsSoloed(2));
		TestFalse(TEXT("The new layer is active"), Track->IsRowEvalDisabled(0, false));
		TestFalse(TEXT("Deactivation leaves its old row"), Track->IsRowEvalDisabled(1, false));
		TestTrue(TEXT("Deactivation moves down with its layer"), Track->IsRowEvalDisabled(2, false));
		TestNull(TEXT("The new layer has no row metadata"), Track->FindTrackRowMetadata(0));
		TestNull(TEXT("Row metadata leaves its old row"), Track->FindTrackRowMetadata(2));
		TestNotNull(TEXT("The empty layer's row metadata moves down with it"), Track->FindTrackRowMetadata(3));

		UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, 1);
		TestTrue(TEXT("Layers and rows agree after the removal"), AreLayersConsistent(Track));
		TestFalse(TEXT("The removed layer's mute goes with it"), RowState->IsMuted(0) || RowState->IsMuted(1) || RowState->IsMuted(2));
		TestTrue(TEXT("Solo moves up with its layer"), RowState->IsSoloed(1));
		TestTrue(TEXT("Deactivation moves up with its layer"), Track->IsRowEvalDisabled(1, false));
		TestFalse(TEXT("Deactivation leaves the vacated row"), Track->IsRowEvalDisabled(2, false));
		TestNotNull(TEXT("The empty layer's row metadata moves up with it"), Track->FindTrackRowMetadata(2));
		TestNull(TEXT("The vacated last row keeps no metadata"), Track->FindTrackRowMetadata(3));

		UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, 2);
		TestNull(TEXT("Removing the last layer drops its row metadata"), Track->FindTrackRowMetadata(2));
	});

	It("undoes a layer move in one step", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneSection* First = Fixture.AddAnimation(0);
		Fixture.AddAnimation(1);
		const TArray<TObjectPtr<UMovieSceneAnimationMixerLayer>> Before = Fixture.Track->GetLayers();

		FScopedTestTransactionBuffer TransactionBuffer;
		UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(Fixture.Track.Get(), 0, 1);
		TestEqual(TEXT("Moved"), Fixture.Track->GetLayers()[1].Get(), Before[0].Get());
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Layer order restored"), Fixture.Track->GetLayers() == Before);
		TestEqual(TEXT("Section row restored"), First->GetRowIndex(), 0);
		TestTrue(TEXT("Layers and rows agree after undo"), AreLayersConsistent(Fixture.Track.Get()));
	});

	It("rejects layer moves outside the layers without changing the track", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		Fixture.AddAnimation(0);
		Fixture.AddAnimation(1);
		const TArray<TObjectPtr<UMovieSceneAnimationMixerLayer>> Before = Fixture.Track->GetLayers();
		UAsyncFunctionResultVoid* Below = UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(Fixture.Track.Get(), -1, 0);
		UAsyncFunctionResultVoid* Above = UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(Fixture.Track.Get(), 0, 2);
		UAsyncFunctionResultVoid* Null = UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(nullptr, 0, 1);
		TestTrue(TEXT("Negative index fails"), Below->Error.Contains(TEXT("layer count minus one")));
		TestTrue(TEXT("Index at the count fails"), Above->Error.Contains(TEXT("layer count minus one")));
		TestTrue(TEXT("Null track fails"), Null->Error.Contains(TEXT("null")));
		TestTrue(TEXT("Layers unchanged"), Fixture.Track->GetLayers() == Before);

		Fixture.Sequence->GetMovieScene()->SetReadOnly(true);
		UAsyncFunctionResultVoid* ReadOnly = UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(Fixture.Track.Get(), 0, 1);
		Fixture.Sequence->GetMovieScene()->SetReadOnly(false);
		TestTrue(FString::Printf(TEXT("Read-only scene fails: '%s'"), *ReadOnly->Error), ReadOnly->Error.Contains(TEXT("read-only")));
		TestTrue(TEXT("Layers unchanged by read-only move"), Fixture.Track->GetLayers() == Before);
	});

	It("moves a section to another layer with set_row_index and rebuilds both layers' transitions", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Fixture.Track.Get();
		const int32 HalfSecond = Track->GetTypedOuter<UMovieScene>()->GetTickResolution().AsFrameNumber(0.5).Value;
		UMovieSceneSection* Walk = Fixture.AddAnimation(0, 0);
		UMovieSceneSection* Run = Fixture.AddAnimation(0, HalfSecond);
		UMovieSceneSection* Idle = Fixture.AddAnimation(1, 0);
		if (!TestNotNull(TEXT("Crossfade on the first layer"), Track->FindTransitionForPair(Walk, Run)))
		{
			return;
		}

		UMovieSceneSectionExtensions::SetSectionRowIndex(Run, 1);

		TestEqual(TEXT("Row index"), Run->GetRowIndex(), 1);
		TestEqual(TEXT("Listed by the second layer"), Fixture.LayerIndexOf(Run), 1);
		TestTrue(TEXT("Layers and rows agree"), AreLayersConsistent(Track));
		TestNull(TEXT("First layer's crossfade is gone"), Track->FindTransitionForPair(Walk, Run));
		TestTrue(TEXT("First layer holds no transitions"), !Algo::AnyOf(Track->GetLayer(0)->GetSections(), [](const UMovieSceneSection* Section)
		{
			return Section->IsA<UMovieSceneAnimTransitionSectionBase>();
		}));
		TestNotNull(TEXT("Second layer blends into the moved section"), Track->FindTransitionForPair(Idle, Run));
	});

	It("keeps layers and transitions in step when a section's own SetRowIndex moves it, and puts back a refused row", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Fixture.Track.Get();
		const int32 HalfSecond = Track->GetTypedOuter<UMovieScene>()->GetTickResolution().AsFrameNumber(0.5).Value;
		UMovieSceneSection* Walk = Fixture.AddAnimation(0, 0);
		UMovieSceneSection* Run = Fixture.AddAnimation(0, HalfSecond);
		UMovieSceneSection* Idle = Fixture.AddAnimation(1, 0);

		Run->SetRowIndex(1);
		TestEqual(TEXT("Listed by the second layer"), Fixture.LayerIndexOf(Run), 1);
		TestTrue(TEXT("Layers and rows agree"), AreLayersConsistent(Track));
		TestNull(TEXT("First layer's crossfade is gone"), Track->FindTransitionForPair(Walk, Run));
		TestNotNull(TEXT("Second layer blends into the moved section"), Track->FindTransitionForPair(Idle, Run));

		Track->AddChildTrack(Fixture.Binding, UMovieSceneFloatTrack::StaticClass(), 2);
		AddExpectedMessage(TEXT("cannot move to row"), EAutomationExpectedMessageFlags::Contains, 3);
		AddExpectedMessage(TEXT("follows its decoration and stays on layer"), EAutomationExpectedMessageFlags::Contains, 1);
		Run->SetRowIndex(2);
		TestEqual(TEXT("A child-track layer is refused and the row put back"), Run->GetRowIndex(), 1);
		Run->SetRowIndex(7);
		TestEqual(TEXT("A row past the layers is refused and the row put back"), Run->GetRowIndex(), 1);
		TestTrue(TEXT("Layers and rows still agree"), AreLayersConsistent(Track));

		UMovieSceneSection* Crossfade = Track->FindTransitionForPair(Idle, Run);
		UObject* Mask = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Track->GetLayers()[1], UMovieSceneAnimationMaskDecoration::StaticClass());
		const TArray<UMovieSceneSection*> MaskSections = Mask ? UMovieSceneDecorationContainerExtensions::GetDecorationSections(Mask) : TArray<UMovieSceneSection*>();
		if (TestNotNull(TEXT("Crossfade on the second layer"), Crossfade) && TestEqual(TEXT("One mask section"), MaskSections.Num(), 1))
		{
			Crossfade->SetRowIndex(0);
			TestEqual(TEXT("A transition stays on the row of the layer that lists it"), Crossfade->GetRowIndex(), 1);
			TestEqual(TEXT("The transition is still listed by its layer"), Fixture.LayerIndexOf(Crossfade), 1);
			TestEqual(TEXT("A new mask section starts on its layer's row"), MaskSections[0]->GetRowIndex(), 1);
			MaskSections[0]->SetRowIndex(2);
			TestEqual(TEXT("A decoration section stays on the row of the layer whose decoration holds it"), MaskSections[0]->GetRowIndex(), 1);
		}
	});

	It("appends a layer for a row at the layer count and undoes a section move in one step", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneSection* Section = Fixture.AddAnimation(0);
		Fixture.AddAnimation(1);

		FScopedTestTransactionBuffer TransactionBuffer;
		{
			FScopedTransaction Transaction(FText::FromString(TEXT("Move to new layer")));
			UMovieSceneSectionExtensions::SetSectionRowIndex(Section, 2);
		}
		TestEqual(TEXT("New layer appended"), Fixture.Track->GetLayers().Num(), 3);
		TestEqual(TEXT("Listed by the new layer"), Fixture.LayerIndexOf(Section), 2);
		TestTrue(TEXT("Layers and rows agree"), AreLayersConsistent(Fixture.Track.Get()));

		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Row restored"), Section->GetRowIndex(), 0);
		TestEqual(TEXT("Listed by its first layer again"), Fixture.LayerIndexOf(Section), 0);
		TestTrue(TEXT("Layers and rows agree after undo"), AreLayersConsistent(Fixture.Track.Get()));
	});

	It("refuses section rows past the layer count, child-track layers and transitions, leaving them in place", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Fixture.Track.Get();
		const int32 HalfSecond = Track->GetTypedOuter<UMovieScene>()->GetTickResolution().AsFrameNumber(0.5).Value;
		UMovieSceneSection* Walk = Fixture.AddAnimation(0, 0);
		UMovieSceneSection* Run = Fixture.AddAnimation(0, HalfSecond);
		UMovieSceneAnimTransitionSectionBase* Crossfade = Track->FindTransitionForPair(Walk, Run);
		UMovieSceneTrack* ChildTrack = Track->AddChildTrack(Fixture.Binding, UMovieSceneFloatTrack::StaticClass(), 1);
		if (!TestNotNull(TEXT("Crossfade"), Crossfade) || !TestNotNull(TEXT("Child track"), ChildTrack))
		{
			return;
		}

		const TArray<FString> Errors = CaptureErrors([Walk, Crossfade]()
		{
			UMovieSceneSectionExtensions::SetSectionRowIndex(Walk, 5);
			UMovieSceneSectionExtensions::SetSectionRowIndex(Walk, 1);
			UMovieSceneSectionExtensions::SetSectionRowIndex(Crossfade, 2);
		});
		if (TestEqual(TEXT("One error per refused move"), Errors.Num(), 3))
		{
			TestTrue(Errors[0], Errors[0].Contains(TEXT("does not allow the section on row 5")));
			TestTrue(Errors[1], Errors[1].Contains(TEXT("does not allow the section on row 1")));
			TestTrue(Errors[2], Errors[2].Contains(TEXT("does not allow the section on row 2")));
		}
		TestEqual(TEXT("Walk stays on its layer"), Fixture.LayerIndexOf(Walk), 0);
		TestEqual(TEXT("Walk row unchanged"), Walk->GetRowIndex(), 0);
		TestEqual(TEXT("Crossfade row unchanged"), Crossfade->GetRowIndex(), 0);
		TestEqual(TEXT("Layer count unchanged"), Track->GetLayers().Num(), 2);
		TestNotNull(TEXT("Crossfade kept"), Track->FindTransitionForPair(Walk, Run));
	});

	LatentIt("adds an animation to an existing layer and to an appended one, starting at a display frame", [this](const FDoneDelegate& Done)
	{
		const TSharedRef<FLayerFixture> Fixture = MakeShared<FLayerFixture>();
		if (!TestTrue(TEXT("Fixture ready"), Fixture->IsReady()))
		{
			Done.Execute();
			return;
		}
		UMovieSceneSection* Reference = Fixture->AddAnimation(0);
		UMovieSceneAnimMixerSectionAsyncResult* Existing = UMovieSceneAnimMixerTrackExtensions::AddSkeletalAnimationSectionAsync(
			Fixture->Track.Get(), 0, 60, Fixture->Animation.Get());
		UMovieSceneAnimMixerSectionAsyncResult* Appended = UMovieSceneAnimMixerTrackExtensions::AddSkeletalAnimationSectionAsync(
			Fixture->Track.Get(), 1, 0, Fixture->Animation.Get());
		WhenComplete(this, Appended, [this, Fixture, Reference, Existing, Appended, Done]()
		{
			TestTrue(TEXT("The first add has completed"), Existing->bIsComplete);
			TestTrue(FString::Printf(TEXT("Existing layer: '%s'"), *Existing->Error), Existing->Error.IsEmpty());
			UMovieSceneSkeletalAnimationSection* OnExisting = Cast<UMovieSceneSkeletalAnimationSection>(Existing->Value);
			UMovieSceneSkeletalAnimationSection* OnAppended = Cast<UMovieSceneSkeletalAnimationSection>(Appended->Value);
			if (!TestNotNull(TEXT("Section on the existing layer"), OnExisting) || !TestNotNull(TEXT("Section on the appended layer"), OnAppended))
			{
				Done.Execute();
				return;
			}
			const UMovieScene* MovieScene = Fixture->Sequence->GetMovieScene();
			TestEqual(TEXT("Starts at the display frame"), OnExisting->GetInclusiveStartFrame(),
				FFrameRate::TransformTime(FFrameTime(60), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).FloorToFrame());
			TestEqual(TEXT("Lasts the animation's length, as the Animation menu makes it"),
				OnExisting->GetRange().Size<FFrameNumber>(), Reference->GetRange().Size<FFrameNumber>());
			TestEqual(TEXT("Plays the animation"), OnExisting->Params.Animation.Get(), static_cast<UAnimSequenceBase*>(Fixture->Animation.Get()));
			TestEqual(TEXT("Listed by the existing layer"), Fixture->LayerIndexOf(OnExisting), 0);
			TestEqual(TEXT("Listed by the appended layer"), Fixture->LayerIndexOf(OnAppended), 1);
			TestEqual(TEXT("One layer appended"), Fixture->Track->GetLayers().Num(), 2);
			TestTrue(TEXT("Layers and rows agree"), AreLayersConsistent(Fixture->Track.Get()));
			Done.Execute();
		});
	});

	It("refuses animations and placements the layer's Animation menu would not add", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		Fixture.AddAnimation(0);
		Fixture.Track.Get()->AddChildTrack(Fixture.Binding, UMovieSceneFloatTrack::StaticClass(), 1);
		const int32 SectionsBefore = Fixture.Track->GetAllSections().Num();
		auto Add = [&Fixture](int32 LayerIndex, int32 StartFrame, UAnimSequenceBase* Animation)
		{
			return UMovieSceneAnimMixerTrackExtensions::AddSkeletalAnimationSectionAsync(Fixture.Track.Get(), LayerIndex, StartFrame, Animation)->Error;
		};
		TestTrue(TEXT("Null track"), UMovieSceneAnimMixerTrackExtensions::AddSkeletalAnimationSectionAsync(nullptr, 0, 0, Fixture.Animation.Get())->Error
			.StartsWith(TEXT("AddSkeletalAnimationSection: Cannot access a null animation mixer track")));
		TestEqual(TEXT("Null animation"), Add(0, 0, nullptr), FString(TEXT("AddSkeletalAnimationSection: the asset is null or invalid")));
		TestEqual(TEXT("Layer past the count"), Add(3, 0, Fixture.Animation.Get()),
			FString(TEXT("AddSkeletalAnimationSection: the layer index must be between zero and the layer count")));
		TestEqual(TEXT("Negative layer"), Add(-1, 0, Fixture.Animation.Get()),
			FString(TEXT("AddSkeletalAnimationSection: the layer index must be between zero and the layer count")));
		TestEqual(TEXT("Child-track layer"), Add(1, 0, Fixture.Animation.Get()),
			FString(TEXT("AddSkeletalAnimationSection: the layer holds a child track, which occupies the whole layer")));
		TestEqual(TEXT("Overflowing start"), Add(0, MAX_int32, Fixture.Animation.Get()),
			FString(TEXT("AddSkeletalAnimationSection: the item would extend outside the supported frame range")));
		TestEqual(TEXT("Nothing added"), Fixture.Track->GetAllSections().Num(), SectionsBefore);
		TestEqual(TEXT("No layer appended"), Fixture.Track->GetLayers().Num(), 2);

		UMovieSceneAnimationMixerTrack* Unbound = Fixture.Sequence->GetMovieScene()->AddTrack<UMovieSceneAnimationMixerTrack>();
		TestEqual(TEXT("Track without a binding"), UMovieSceneAnimMixerTrackExtensions::AddSkeletalAnimationSectionAsync(Unbound, 0, 0, Fixture.Animation.Get())->Error,
			FString(TEXT("AddSkeletalAnimationSection: no object binding owns the animation mixer track")));
		TestEqual(TEXT("Nothing added to the unbound track"), Unbound->GetAllSections().Num(), 0);
	});

	LatentIt("adds an empty animation mixer as the child track of an empty layer", [this](const FDoneDelegate& Done)
	{
		const TSharedRef<FLayerFixture> Fixture = MakeShared<FLayerFixture>();
		if (!TestTrue(TEXT("Fixture ready"), Fixture->IsReady()))
		{
			Done.Execute();
			return;
		}
		Fixture->AddAnimation(0);
		TestEqual(TEXT("A layer with sections is refused"), UMovieSceneAnimMixerTrackExtensions::AddChildMixerTrackAsync(Fixture->Track.Get(), 0)->Error,
			FString(TEXT("AddChildMixerTrack: the layer is not empty, and a child track occupies the whole layer")));
		TestEqual(TEXT("No child track added to the occupied layer"), Fixture->Track->GetLayer(0)->GetChildTrack(), static_cast<UMovieSceneTrack*>(nullptr));

		UMovieSceneAnimMixerTrackAsyncResult* Result = UMovieSceneAnimMixerTrackExtensions::AddChildMixerTrackAsync(Fixture->Track.Get(), 1);
		WhenComplete(this, Result, [this, Fixture, Result, Done]()
		{
			UMovieSceneAnimationMixerTrack* Child = Cast<UMovieSceneAnimationMixerTrack>(Result->Value);
			if (TestNotNull(TEXT("An animation mixer child track"), Child) && TestEqual(TEXT("One layer appended"), Fixture->Track->GetLayers().Num(), 2))
			{
				TestEqual(TEXT("The appended layer holds it"), Fixture->Track->GetLayer(1)->GetChildTrack(), static_cast<UMovieSceneTrack*>(Child));
				TestTrue(TEXT("The child mixer starts with no sections"), Child->GetAllSections().IsEmpty());
				const FMovieSceneBinding* Binding = Fixture->Sequence->GetMovieScene()->FindBinding(Fixture->Binding);
				TestTrue(TEXT("The track's binding owns the child track"), Binding && Binding->GetTracks().Contains(Child));
			}
			Done.Execute();
		});
	});

	It("removes one Mask section of a layer through remove_section, then the decoration with the last one", [this]()
	{
		FLayerFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		Fixture.AddAnimation(0);
		UMovieSceneAnimationMixerLayer* Layer = Fixture.Track->GetLayer(0);
		UObject* Mask = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, UMovieSceneAnimationMaskDecoration::StaticClass());
		UMovieSceneSection* Second = Mask ? UMovieSceneDecorationContainerExtensions::CreateAndAddDecorationSection(Mask) : nullptr;
		TArray<UMovieSceneSection*> Sections = Mask ? UMovieSceneDecorationContainerExtensions::GetDecorationSections(Mask) : TArray<UMovieSceneSection*>();
		if (!TestNotNull(TEXT("Mask"), Mask) || !TestNotNull(TEXT("Second mask section"), Second) || !TestEqual(TEXT("Two mask sections"), Sections.Num(), 2))
		{
			return;
		}
		UMovieSceneSection* First = Sections[0] == Second ? Sections[1] : Sections[0];

		const TArray<FString> Errors = CaptureErrors([&Fixture, Second]()
		{
			UMovieSceneTrackExtensions::RemoveSection(Fixture.Track.Get(), Second);
		});
		TestEqual(TEXT("No error"), Errors.Num(), 0);
		const TArray<UMovieSceneSection*> Remaining = UMovieSceneDecorationContainerExtensions::GetDecorationSections(Mask);
		TestEqual(TEXT("One mask section left"), Remaining.Num(), 1);
		TestTrue(TEXT("The other section is kept"), Remaining.Contains(First));
		TestEqual(TEXT("The mask is kept"), Layer->FindDecoration<UMovieSceneAnimationMaskDecoration>(), Cast<UMovieSceneAnimationMaskDecoration>(Mask));

		UMovieSceneTrackExtensions::RemoveSection(Fixture.Track.Get(), First);
		TestNull(TEXT("Removing the last section removes the mask"), Layer->FindDecoration<UMovieSceneAnimationMaskDecoration>());

		UMovieSceneAnimationMixerTrack* OtherTrack = Fixture.Sequence->GetMovieScene()->AddTrack<UMovieSceneAnimationMixerTrack>(Fixture.Binding);
		OtherTrack->AddNewAnimationOnRow(FFrameNumber(0), Fixture.Animation.Get(), 0);
		UObject* OtherMask = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(OtherTrack->GetLayer(0), UMovieSceneAnimationMaskDecoration::StaticClass());
		const TArray<UMovieSceneSection*> OtherSections = OtherMask ? UMovieSceneDecorationContainerExtensions::GetDecorationSections(OtherMask) : TArray<UMovieSceneSection*>();
		if (TestEqual(TEXT("Other track's mask section"), OtherSections.Num(), 1))
		{
			const TArray<FString> ForeignErrors = CaptureErrors([&Fixture, &OtherSections]()
			{
				UMovieSceneTrackExtensions::RemoveSection(Fixture.Track.Get(), OtherSections[0]);
			});
			TestTrue(TEXT("Another track's mask section is refused"), ForeignErrors.Num() == 1 && ForeignErrors[0].Contains(TEXT("does not belong")));
			TestEqual(TEXT("Other mask section kept"), UMovieSceneDecorationContainerExtensions::GetDecorationSections(OtherMask).Num(), 1);
		}
	});

	LatentIt("gives layer, section and decoration rows their own outliner paths and refreshes them after a layer move",
		FTimespan::FromSeconds(30), [this](const FDoneDelegate& Done)
	{
		TSharedPtr<FLayerFixture> Fixture = MakeShared<FLayerFixture>();
		if (!TestTrue(TEXT("Fixture ready"), Fixture->IsReady()))
		{
			Done.Execute();
			return;
		}
		UMovieSceneSection* Moved = Fixture->AddAnimation(0);
		UMovieSceneSection* Stayed = Fixture->AddAnimation(1);
		if (!TestTrue(TEXT("Sequence open in Sequencer"), Fixture->Open()))
		{
			Done.Execute();
			return;
		}

		// Each layer's single section, as the outliner lists it under that layer's row.
		auto SectionUnderLayer = [](const FLevelSequenceOutlinerNodeHandle& Layer)
		{
			const TArray<FLevelSequenceOutlinerNodeHandle> Children = GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>()
				->GetOutlinerChildren(Layer, TEXT("FSectionOutlinerModel"));
			return Children.Num() == 1 ? Children[0].NodePath : FString();
		};

		UAsyncFunctionResultVoid* Opened = NewObject<UAsyncFunctionResultVoid>();
		UE::Sequencer::CompleteAfterWorldTick(Opened);
		WhenComplete(this, Opened, [this, Fixture, Moved, Stayed, Done, SectionUnderLayer]()
		{
			ULevelSequenceEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>();
			const TArray<FLevelSequenceOutlinerNodeHandle> Layers = GetNodesOfType(TEXT("FAnimationMixerLayerModel"));
			if (!TestEqual(TEXT("Both layer rows are addressable"), Layers.Num(), 2))
			{
				Done.Execute();
				return;
			}
			TestNotEqual(TEXT("Layer rows have distinct paths"), Layers[0].NodePath, Layers[1].NodePath);
			TestEqual(TEXT("Both layers expand by path"), Subsystem->SetNodesExpandedByPath({ Layers[0].NodePath, Layers[1].NodePath }, true), 2);
			TestTrue(TEXT("The first layer is expanded"), Subsystem->IsNodeExpandedByPath(Layers[0].NodePath));
			TestTrue(TEXT("Before the move, the first layer lists its section"), SectionUnderLayer(Layers[0]).EndsWith(Moved->GetName()));
			TestTrue(TEXT("Before the move, the second layer lists its section"), SectionUnderLayer(Layers[1]).EndsWith(Stayed->GetName()));
			Subsystem->SetNodeLocked({ Layers[0] }, true);
			TestTrue(TEXT("Locking an expanded layer row locks its sections"), Moved->IsLocked());
			Subsystem->SetNodeLocked({ Layers[0] }, false);
			TestFalse(TEXT("Unlocking it unlocks them"), Moved->IsLocked());

			// Expanding a layer rebuilds the rows under it, so these calls reach rows whose view models were replaced.
			TArray<FString> LayerAndSectionPaths;
			for (const TCHAR* Type : { TEXT("FAnimationMixerLayerModel"), TEXT("FSectionOutlinerModel") })
			{
				for (const FLevelSequenceOutlinerNodeHandle& Node : GetNodesOfType(Type))
				{
					LayerAndSectionPaths.Add(Node.NodePath);
				}
			}
			auto AreAllExpanded = [Subsystem, &LayerAndSectionPaths]()
			{
				return !Algo::AnyOf(LayerAndSectionPaths, [Subsystem](const FString& Path)
				{
					return !Subsystem->IsNodeExpandedByPath(Path);
				});
			};
			TestTrue(TEXT("Layer and section rows are listed"), LayerAndSectionPaths.Num() >= 4);
			TestEqual(TEXT("Expanding layers and their sections in one batch raises nothing"),
				CaptureErrors([Subsystem, &LayerAndSectionPaths]() { Subsystem->SetNodesExpandedByPath(LayerAndSectionPaths, true); }).Num(), 0);
			TestTrue(TEXT("Every layer and section row in the batch is expanded"), AreAllExpanded());
			TestEqual(TEXT("Expanding everything while expanded raises nothing"), CaptureErrors([Subsystem]() { Subsystem->ExpandAllOutlinerNodes(true); }).Num(), 0);
			TestEqual(TEXT("Collapsing everything raises nothing"), CaptureErrors([Subsystem]() { Subsystem->ExpandAllOutlinerNodes(false); }).Num(), 0);
			TestFalse(TEXT("Collapsing everything collapses the layers"), Subsystem->IsNodeExpandedByPath(Layers[0].NodePath));
			TestEqual(TEXT("Expanding everything from collapsed raises nothing"), CaptureErrors([Subsystem]() { Subsystem->ExpandAllOutlinerNodes(true); }).Num(), 0);
			TestTrue(TEXT("Expanding everything reaches the section rows the layers create"), AreAllExpanded());

			// Collapsing a layer removes its section rows, so collapse-all must reach them before their layer.
			const TArray<FLevelSequenceOutlinerNodeHandle> SectionRows = GetNodesOfType(TEXT("FSectionOutlinerModel"));
			Subsystem->ExpandAllOutlinerNodes(false);
			Subsystem->SetNodesExpandedByPath({ Layers[0].NodePath, Layers[1].NodePath }, true);
			TestFalse(TEXT("Section rows come back collapsed after collapse-all"), Algo::AnyOf(SectionRows, [Subsystem](const FLevelSequenceOutlinerNodeHandle& Row)
			{
				return Subsystem->IsNodeExpandedByPath(Row.NodePath);
			}));
			Subsystem->SetNodesExpandedByPath(LayerAndSectionPaths, true);
			Subsystem->SetNodesExpandedByPath(LayerAndSectionPaths, false);
			Subsystem->SetNodesExpandedByPath({ Layers[0].NodePath, Layers[1].NodePath }, true);
			TestFalse(TEXT("Collapsing layers and sections in one batch collapses the sections too"), Algo::AnyOf(SectionRows, [Subsystem](const FLevelSequenceOutlinerNodeHandle& Row)
			{
				return Subsystem->IsNodeExpandedByPath(Row.NodePath);
			}));
			Subsystem->ExpandAllOutlinerNodes(true);

			TestTrue(TEXT("The Root Motion Target row is addressable"), GetNodesOfType(TEXT("FDecorationOutlinerModel")).Num() > 0);
			TestFalse(TEXT("No outliner row is ambiguous"), Algo::AnyOf(Subsystem->GetOutlinerTree(), [](const FLevelSequenceOutlinerTreeNode& Node)
			{
				return Node.bIsPathAmbiguous;
			}));

			UAsyncFunctionResultVoid* Result = UMovieSceneAnimMixerTrackExtensions::MoveLayerAsync(Fixture->Track.Get(), 0, 1);
			WhenComplete(this, Result, [this, Fixture, Moved, Stayed, Done, SectionUnderLayer]()
			{
				const TArray<FLevelSequenceOutlinerNodeHandle> MovedLayers = GetNodesOfType(TEXT("FAnimationMixerLayerModel"));
				if (TestEqual(TEXT("Both layer rows are still addressable"), MovedLayers.Num(), 2))
				{
					TestTrue(TEXT("The moved layer is listed second"), MovedLayers[1].NodePath.EndsWith(Fixture->Track->GetLayers()[1]->GetName()));
					TestTrue(TEXT("The moved section is under the moved layer"), SectionUnderLayer(MovedLayers[1]).EndsWith(Moved->GetName()));
					TestTrue(TEXT("The other section is under the other layer"), SectionUnderLayer(MovedLayers[0]).EndsWith(Stayed->GetName()));
				}
				Done.Execute();
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
