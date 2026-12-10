// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for the AnimGen Animation Database annotations and frame-range queries. No GPU or training.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "UAFRigEvalHarness.h"

#include "AnimDatabase.h"
#include "AnimDatabaseFrameRanges.h"
#include "AnimNextTest.h"
#include "Animation/AnimSequence.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::UAF::Coverage::AnimDatabase
{
	// Places a String Annotation notify state spanning [InStart, InEnd] seconds on InSequence (same approach as
	// NotifyHandlerTests.cpp: IAnimationDataController does not expose notify tracks)
	inline void AddStringAnnotation(UAnimSequence* InSequence, const FString& InAnnotation, float InStart, float InEnd)
	{
		UAnimNotifyState_AnimDatabaseStringAnnotation* State = NewObject<UAnimNotifyState_AnimDatabaseStringAnnotation>(InSequence, NAME_None, RF_Transient);
		State->Annotations.Add(InAnnotation);

		FAnimNotifyEvent NotifyEvent;
		NotifyEvent.NotifyName = TEXT("CovAnnotation");
		NotifyEvent.NotifyStateClass = State;
		NotifyEvent.SetTime(InStart);
		NotifyEvent.SetDuration(InEnd - InStart);
		NotifyEvent.TrackIndex = 0;
		const int32 NotifyIndex = InSequence->Notifies.Add(NotifyEvent);
		if (InSequence->AnimNotifyTracks.Num() == 0)
		{
			FAnimNotifyTrack Track;
			Track.TrackName = TEXT("CovTrack");
			Track.TrackColor = FLinearColor::White;
			InSequence->AnimNotifyTracks.Add(MoveTemp(Track));
		}
		InSequence->AnimNotifyTracks[0].Notifies.Add(&InSequence->Notifies[NotifyIndex]);
	}

	inline void AddSyncMarker(UAnimSequence* InSequence, FName InName, float InTime)
	{
		FAnimSyncMarker Marker;
		Marker.MarkerName = InName;
		Marker.Time = InTime;
		Marker.TrackIndex = 0;
		InSequence->AuthoredSyncMarkers.Add(Marker);
		InSequence->RefreshSyncMarkerDataFromAuthored();
	}
}

TEST_CLASS(FUAFAnimDatabaseTests, "Animation.UAF.Coverage.AnimGen.AnimDatabase")
{
	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// CovID: G4-073 - String Annotation notify state + frame-range queries (clip, notify state, sync marker, Not) return
	// exact frame boundaries. Convention (AnimDatabaseFrameRanges.cpp MakeFrameRangesFromAnimNotifyStateWithPredicate):
	// start = round(t0 * fps), end = round(t1 * fps + 1) exclusive.
	TEST_METHOD(AnnotationAndFrameRangeQueriesReturnExactRanges)
	{
		using namespace UE::UAF::Coverage::AnimDatabase;
		using namespace UE::UAF::Coverage::RigEval;

		USkeletalMesh* Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh, TEXT("SkeletalCube must load")));
		TStrongObjectPtr<UAnimSequence> SeqA(MakeAnimatedSequence(Mesh->GetSkeleton(), TEXT("UAFCovDB_A")));
		TStrongObjectPtr<UAnimSequence> SeqB(MakeAnimatedSequence(Mesh->GetSkeleton(), TEXT("UAFCovDB_B")));
		AddStringAnnotation(SeqA.Get(), TEXT("CovWalk"), 0.2f, 0.5f);
		AddSyncMarker(SeqA.Get(), TEXT("CovFoot"), 0.4f);

		TStrongObjectPtr<UAnimDatabase> Database(NewObject<UAnimDatabase>(GetTransientPackage(), NAME_None, RF_Transient));
		Database->Skeleton = Mesh->GetSkeleton();
		Database->FrameRate = FFrameRate(30, 1);
		Database->Entries = { SeqA.Get(), SeqB.Get() };

		ASSERT_THAT(AreEqual(2, Database->GetSequenceNum()));
		const int32 FramesA = Database->GetSequenceFrameNum(0);
		ASSERT_THAT(AreEqual(31, FramesA, TEXT("A 1 s clip at 30 fps has 31 database frames")));

		const FAnimDatabaseFrameRanges All = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromDatabase(Database.Get());
		ASSERT_THAT(AreEqual(2, UAnimDatabaseFrameRangesLibrary::FrameRangesTotalRangeNum(All), TEXT("Whole database: one range per clip")));
		ASSERT_THAT(AreEqual(62, UAnimDatabaseFrameRangesLibrary::FrameRangesTotalFrameNum(All), TEXT("Whole database: 31 + 31 frames")));

		// Clip query
		const FAnimDatabaseFrameRanges ClipB = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromAnimSequence(Database.Get(), All, SeqB.Get());
		ASSERT_THAT(IsTrue(UAnimDatabaseFrameRangesLibrary::FrameRangesEqual(ClipB, UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromSequenceRange(Database.Get(), 1, 0, 31)),
			TEXT("Clip query returns exactly clip B, frames [0, 31)")));

		// String annotation 0.2 s .. 0.5 s -> frames [6, 16)
		const FAnimDatabaseFrameRanges Walk = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromStringAnnotation(Database.Get(), All, TEXT("CovWalk"), UAnimNotifyState_AnimDatabaseStringAnnotation::StaticClass());
		ASSERT_THAT(IsTrue(UAnimDatabaseFrameRangesLibrary::FrameRangesEqual(Walk, UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromSequenceRange(Database.Get(), 0, 6, 10)),
			FString::Printf(TEXT("Annotation query returns clip A frames [6, 16), got %d range(s) / %d frame(s)"), UAnimDatabaseFrameRangesLibrary::FrameRangesTotalRangeNum(Walk), UAnimDatabaseFrameRangesLibrary::FrameRangesTotalFrameNum(Walk))));
		const FAnimDatabaseFrameRanges Missing = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromStringAnnotation(Database.Get(), All, TEXT("CovRun"), UAnimNotifyState_AnimDatabaseStringAnnotation::StaticClass());
		ASSERT_THAT(AreEqual(0, UAnimDatabaseFrameRangesLibrary::FrameRangesTotalFrameNum(Missing), TEXT("An annotation nobody placed matches nothing")));

		// Not: everything outside the notify state = A [0, 6) + A [16, 31) + all of B
		const FAnimDatabaseFrameRanges NotWalk = UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromAnimNotifyStateNotActive(Database.Get(), All, UAnimNotifyState_AnimDatabaseStringAnnotation::StaticClass());
		const FAnimDatabaseFrameRanges ExpectedNot = UAnimDatabaseFrameRangesLibrary::FrameRangesUnionFromArray(
		{
			UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromSequenceRange(Database.Get(), 0, 0, 6),
			UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromSequenceRange(Database.Get(), 0, 16, 15),
			UAnimDatabaseFrameRangesLibrary::MakeFrameRangesFromSequenceRange(Database.Get(), 1, 0, 31),
		});
		ASSERT_THAT(IsTrue(UAnimDatabaseFrameRangesLibrary::FrameRangesEqual(NotWalk, ExpectedNot),
			FString::Printf(TEXT("Not-active query is the exact complement, got %d range(s) / %d frame(s)"), UAnimDatabaseFrameRangesLibrary::FrameRangesTotalRangeNum(NotWalk), UAnimDatabaseFrameRangesLibrary::FrameRangesTotalFrameNum(NotWalk))));
		ASSERT_THAT(AreEqual(52, UAnimDatabaseFrameRangesLibrary::FrameRangesTotalFrameNum(NotWalk), TEXT("62 - 10 frames are outside the annotation")));

		// Sync marker at 0.4 s -> frame 12 of clip A
		const FAnimDatabaseFrames Foot = UAnimDatabaseFramesLibrary::MakeFramesFromSyncMarker(Database.Get(), All, TEXT("CovFoot"));
		ASSERT_THAT(IsTrue(UAnimDatabaseFramesLibrary::FramesEqual(Foot, UAnimDatabaseFramesLibrary::MakeFramesFromSequenceAndFrame(Database.Get(), 0, 12)),
			FString::Printf(TEXT("Sync marker query returns clip A frame 12, got %s"), *UAnimDatabaseFramesLibrary::FramesToString(Foot))));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
