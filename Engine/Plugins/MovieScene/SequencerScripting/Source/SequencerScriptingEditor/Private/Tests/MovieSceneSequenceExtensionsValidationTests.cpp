// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Internationalization/Text.h"
#include "Engine/StaticMeshActor.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"
#include "Templates/UnrealTemplate.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FMovieSceneSequenceExtensionsValidationSpec, "SequencerScripting.MovieSceneSequenceExtensionsValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
END_DEFINE_SPEC(FMovieSceneSequenceExtensionsValidationSpec)

void FMovieSceneSequenceExtensionsValidationSpec::Define()
{
	BeforeEach([this]()
	{
		// FFrame::KismetExecutionMessage also logs the (empty) script call stack when called from native code.
		AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, -1);
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		Sequence->GetMovieScene()->SetPlaybackRange(FFrameNumber(0), 240000);
	});

	AfterEach([this]()
	{
		Sequence.Reset();
	});

	Describe("RemoveTrack", [this]()
	{
		It("rejects a null track", [this]()
		{
			UMovieSceneTrack* RootTrack = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
			AddExpectedErrorPlain(TEXT("Cannot call RemoveTrack on a null track"), EAutomationExpectedErrorFlags::Contains, 1);
			TestFalse(TEXT("Null track rejected"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), nullptr));
			TestEqual(TEXT("Existing track retained"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Num(), 1);
			TestTrue(TEXT("Existing track is the root track"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Contains(RootTrack));
		});

		It("keeps the live camera cut when handed a stale camera cut track", [this]()
		{
			UMovieScene* Scene = Sequence->GetMovieScene();
			UMovieSceneTrack* Stale = Scene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass());
			TestTrue(TEXT("Camera cut removed"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Stale));
			TestNull(TEXT("Camera cut cleared"), Scene->GetCameraCutTrack());

			UMovieSceneTrack* Live = Scene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass());
			TestFalse(TEXT("Stale camera cut rejected"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Stale));
			TestTrue(TEXT("Live camera cut retained"), Scene->GetCameraCutTrack() == Live);

			TestTrue(TEXT("Live camera cut removed on request"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), Live));
			TestNull(TEXT("Camera cut cleared again"), Scene->GetCameraCutTrack());
		});

		It("does not remove a track owned by another sequence", [this]()
		{
			const TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
			OtherSequence->Initialize();
			UMovieSceneTrack* ForeignTrack = UMovieSceneSequenceExtensions::AddTrack(OtherSequence.Get(), UMovieSceneBoolTrack::StaticClass());

			UMovieSceneTrack* OwnTrack = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());

			TestFalse(TEXT("Foreign track rejected"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), ForeignTrack));
			TestTrue(TEXT("Foreign track retained"), UMovieSceneSequenceExtensions::GetTracks(OtherSequence.Get()).Contains(ForeignTrack));
			TestEqual(TEXT("Foreign sequence track count unchanged"), UMovieSceneSequenceExtensions::GetTracks(OtherSequence.Get()).Num(), 1);
			TestEqual(TEXT("Own sequence track count unchanged"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Num(), 1);
			TestTrue(TEXT("Own track retained"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).Contains(OwnTrack));
		});

		It("removes root and binding tracks", [this]()
		{
			UMovieSceneTrack* RootTrack = UMovieSceneSequenceExtensions::AddTrack(Sequence.Get(), UMovieSceneBoolTrack::StaticClass());
			TestTrue(TEXT("Root track removed"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), RootTrack));
			TestTrue(TEXT("No tracks left"), UMovieSceneSequenceExtensions::GetTracks(Sequence.Get()).IsEmpty());

			const FGuid BindingID = Sequence->GetMovieScene()->AddPossessable(TEXT("Bound"), AStaticMeshActor::StaticClass());
			UMovieSceneTrack* BindingTrack = NewObject<UMovieSceneBoolTrack>(Sequence->GetMovieScene(), NAME_None, RF_Transactional);
			Sequence->GetMovieScene()->AddGivenTrack(BindingTrack, BindingID);
			TestEqual(TEXT("Binding has the track"), Sequence->GetMovieScene()->FindBinding(BindingID)->GetTracks().Num(), 1);
			TestTrue(TEXT("Binding track removed"), UMovieSceneSequenceExtensions::RemoveTrack(Sequence.Get(), BindingTrack));
			TestTrue(TEXT("Binding has no tracks left"), Sequence->GetMovieScene()->FindBinding(BindingID)->GetTracks().IsEmpty());
			TestTrue(TEXT("Binding itself retained"), Sequence->GetMovieScene()->FindBinding(BindingID) != nullptr);
		});
	});

	It("lists the camera cut track once", [this]()
	{
		UMovieSceneTrack* Cut = Sequence->GetMovieScene()->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass());
		const TArray<UMovieSceneTrack*> Tracks = UMovieSceneSequenceExtensions::GetTracks(Sequence.Get());
		TestEqual(TEXT("One track"), Tracks.Num(), 1);
		TestTrue(TEXT("Camera cut listed"), Tracks.Contains(Cut));
	});

	It("rejects non-positive stored frame rates in playback conversions", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneSequenceExtensions::SetPlaybackStart(Sequence.Get(), 10);
		TestEqual(TEXT("Start before corruption"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 10);

		const FFrameRate ValidTickResolution = Scene->GetTickResolution();
		Scene->SetTickResolutionDirectly(FFrameRate(0, 1));
		const TRange<FFrameNumber> Range = Scene->GetPlaybackRange();

		AddExpectedErrorPlain(TEXT("Movie scene tick resolution must have a positive numerator and denominator"), EAutomationExpectedErrorFlags::Contains, 4);
		TestEqual(TEXT("Invalid start"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), -1);
		TestEqual(TEXT("Invalid end"), UMovieSceneSequenceExtensions::GetPlaybackEnd(Sequence.Get()), -1);
		UMovieSceneSequenceExtensions::SetPlaybackStart(Sequence.Get(), 5);
		UMovieSceneSequenceExtensions::SetPlaybackEnd(Sequence.Get(), 50);
		TestTrue(TEXT("Playback range unchanged"), Scene->GetPlaybackRange() == Range);

		AddExpectedErrorPlain(TEXT("Current tick resolution must have a positive numerator and denominator"), EAutomationExpectedErrorFlags::Contains, 1);
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(24000, 1));
		TestTrue(TEXT("Tick resolution unchanged"), Scene->GetTickResolution() == FFrameRate(0, 1));

		Scene->SetTickResolutionDirectly(ValidTickResolution);
		TestEqual(TEXT("Start readable again"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 10);
		UMovieSceneSequenceExtensions::SetPlaybackEnd(Sequence.Get(), 50);
		TestEqual(TEXT("End writable again"), UMovieSceneSequenceExtensions::GetPlaybackEnd(Sequence.Get()), 50);
	});

	It("rejects an invalid new tick resolution", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameRate Initial = Scene->GetTickResolution();
		AddExpectedErrorPlain(TEXT("Requested tick resolution must have a positive numerator and denominator"), EAutomationExpectedErrorFlags::Contains, 1);
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(0, 1));
		TestTrue(TEXT("Tick resolution unchanged"), Scene->GetTickResolution() == Initial);
		TestEqual(TEXT("Playback end unchanged"), Scene->GetPlaybackRange().GetUpperBoundValue().Value, 240000);
	});

	It("migrates the playback range when the tick resolution changes", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameRate Initial = Scene->GetTickResolution();
		const FFrameRate Doubled(Initial.Numerator * 2, Initial.Denominator);
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), Doubled);
		TestTrue(TEXT("Tick resolution changed"), Scene->GetTickResolution() == Doubled);
		TestEqual(TEXT("Playback start scaled"), Scene->GetPlaybackRange().GetLowerBoundValue().Value, 0);
		TestEqual(TEXT("Playback end scaled"), Scene->GetPlaybackRange().GetUpperBoundValue().Value, 480000);
	});

	It("rejects an invalid binding GUID in GetBindingID", [this]()
	{
		const FMovieSceneBindingProxy Binding(Sequence->GetMovieScene()->AddPossessable(TEXT("Bound"), AStaticMeshActor::StaticClass()), Sequence.Get());
		TestTrue(TEXT("Valid binding resolves"), UMovieSceneSequenceExtensions::GetBindingID(Sequence.Get(), Binding).GetGuid() == Binding.BindingID);

		AddExpectedErrorPlain(TEXT("Cannot get a binding ID for an invalid binding GUID"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Invalid GUID gives an empty ID"), UMovieSceneSequenceExtensions::GetBindingID(Sequence.Get(), FMovieSceneBindingProxy()).IsValid());
	});

	It("records timing, lock and global mark visibility changes in a caller-owned undo transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}

		UMovieScene* Scene = Sequence->GetMovieScene();
		const EMovieSceneEvaluationType InitialEvaluationType = Scene->GetEvaluationType();
		const EUpdateClockSource InitialClockSource = Scene->GetClockSource();
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSequenceExtensionsValidationTests", "EditTiming", "Edit sequence timing"));
			UMovieSceneSequenceExtensions::SetEvaluationType(Sequence.Get(), EMovieSceneEvaluationType::FrameLocked);
			UMovieSceneSequenceExtensions::SetClockSource(Sequence.Get(), EUpdateClockSource::Audio);
			UMovieSceneSequenceExtensions::SetPlaybackRangeLocked(Sequence.Get(), true);
			UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(Sequence.Get(), true);
		}
		TestEqual(TEXT("Evaluation changed"), Scene->GetEvaluationType(), EMovieSceneEvaluationType::FrameLocked);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Evaluation undone"), Scene->GetEvaluationType(), InitialEvaluationType);
		TestEqual(TEXT("Clock undone"), Scene->GetClockSource(), InitialClockSource);
		TestFalse(TEXT("Playback range lock undone"), UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(Sequence.Get()));
		TestFalse(TEXT("Global mark visibility undone"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Sequence.Get()));
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Evaluation redone"), Scene->GetEvaluationType(), EMovieSceneEvaluationType::FrameLocked);
		TestEqual(TEXT("Clock redone"), Scene->GetClockSource(), EUpdateClockSource::Audio);
		TestTrue(TEXT("Playback range lock redone"), UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(Sequence.Get()));
		TestTrue(TEXT("Global mark visibility redone"), UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(Sequence.Get()));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
