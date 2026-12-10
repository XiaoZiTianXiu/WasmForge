// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneTrackSectionLifecycleTests.h"

#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "Tests/MovieSceneTestDataBuilders.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieScene::Test
{

/**
 * Real movie scene hierarchy for exercising concrete engine tracks. The decoration callbacks are
 * gated on a UMovieScene being reachable from the outer chain, so a fixture without one would let
 * these tests pass no matter what the track helpers do.
 */
struct FTrackLifecycleFixture
{
	FTrackLifecycleFixture()
	{
		Sequence = NewObject<UMovieSceneTestSequence>(GetTransientPackage());
		Sequence->Initialize();
		MovieScene = Sequence->GetMovieScene();
		check(MovieScene);
		MovieScene->SetPlaybackRange(TRange<FFrameNumber>(0, 1000));
	}

	template<typename TrackType>
	TrackType* AddTrack()
	{
		return MovieScene->AddTrack<TrackType>();
	}

	/** Attaches a counting decoration to an existing section and zeroes its counters. */
	UTestTrackLifetimeDecoration& Decorate(UMovieSceneSection& Section)
	{
		UTestTrackLifetimeDecoration* Decoration = Section.GetOrCreateDecoration<UTestTrackLifetimeDecoration>();
		check(Decoration);
		Decoration->ResetCounters();
		return *Decoration;
	}

	UMovieSceneTestSequence* Sequence = nullptr;
	UMovieScene* MovieScene = nullptr;
};

} // namespace UE::MovieScene::Test


// UMovieSceneSubTrack::FindOrAddSection is declared unconditionally but only defined under
// WITH_EDITOR, so this test can only be linked in an editor build.
#if WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSubTrackFindOrAddSectionLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.SubTrackFindOrAddSection",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSubTrackFindOrAddSectionLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FTrackLifecycleFixture Fixture;
	UTestLifecycleSubTrack* Track = Fixture.AddTrack<UTestLifecycleSubTrack>();

	bool bSectionAdded = false;
	UMovieSceneSection* Section = Track->FindOrAddSection(100, bSectionAdded);

	TestTrue(TEXT("A section was added"), bSectionAdded);
	TestNotNull(TEXT("A section was created"), Section);
	if (Section == nullptr)
	{
		return false;
	}
	TestEqual(TEXT("Track observed the add"), Track->NumSectionAdded, 1);
	TestTrue(TEXT("Section is on the track"), Track->HasSection(*Section));

	// Sub sections carry no keyable channels, so MovieSceneHelpers::IsSectionKeyable rejects them
	// and FindSection never matches one in an editor build. FindOrAddSection therefore always adds.
	// What matters here is that each section it does add gets the lifecycle exactly once.
	Track->ResetCounters();
	UMovieSceneSection* Second = Track->FindOrAddSection(100, bSectionAdded);

	TestTrue(TEXT("A further section was added"), bSectionAdded);
	TestNotEqual(TEXT("It is a distinct section"), Second, Section);
	TestEqual(TEXT("Exactly one add was observed for it"), Track->NumSectionAdded, 1);
	TestEqual(TEXT("Both sections are on the track"), Track->GetAllSections().Num(), 2);

	return true;
}

#endif // WITH_EDITOR


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAttachTrackAddConstraintLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.AttachTrackAddConstraint",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneAttachTrackAddConstraintLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FTrackLifecycleFixture Fixture;
	UTestLifecycleAttachTrack* Track = Fixture.AddTrack<UTestLifecycleAttachTrack>();

	UMovieSceneSection* Section = Track->AddConstraint(0, 100, NAME_None, NAME_None, FMovieSceneObjectBindingID());

	TestNotNull(TEXT("A constraint section was created"), Section);
	if (Section == nullptr)
	{
		return false;
	}
	TestEqual(TEXT("Track observed the add"), Track->NumSectionAdded, 1);
	TestTrue(TEXT("Section is on the track"), Track->HasSection(*Section));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieScenePathTrackAddConstraintLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.PathTrackAddConstraint",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieScenePathTrackAddConstraintLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FTrackLifecycleFixture Fixture;
	UTestLifecyclePathTrack* Track = Fixture.AddTrack<UTestLifecyclePathTrack>();

	UMovieSceneSection* Section = Track->AddConstraint(0, 100, NAME_None, NAME_None, FMovieSceneObjectBindingID());

	TestNotNull(TEXT("A path section was created"), Section);
	if (Section == nullptr)
	{
		return false;
	}
	TestEqual(TEXT("Track observed the add"), Track->NumSectionAdded, 1);
	TestTrue(TEXT("Section is on the track"), Track->HasSection(*Section));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneParticleTrackAddNewSectionLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.ParticleTrackAddNewSection",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneParticleTrackAddNewSectionLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FTrackLifecycleFixture Fixture;
	UTestLifecycleParticleTrack* Track = Fixture.AddTrack<UTestLifecycleParticleTrack>();

	Track->AddNewSection(0);

	TestEqual(TEXT("One section exists"), Track->GetAllSections().Num(), 1);
	TestEqual(TEXT("Track observed the add"), Track->NumSectionAdded, 1);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneParticleParameterTrackLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.ParticleParameterTrackAddKey",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneParticleParameterTrackLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FTrackLifecycleFixture Fixture;
	UTestLifecycleParticleParameterTrack* Track = Fixture.AddTrack<UTestLifecycleParticleParameterTrack>();

	Track->AddScalarParameterKey(TEXT("Scalar"), 0, 1.f);

	TestEqual(TEXT("A section was created to hold the key"), Track->GetAllSections().Num(), 1);
	TestEqual(TEXT("Track observed the add"), Track->NumSectionAdded, 1);

	// A second key on the same section must not add anything.
	Track->ResetCounters();
	Track->AddScalarParameterKey(TEXT("Scalar"), 50, 2.f);
	TestEqual(TEXT("Still one section"), Track->GetAllSections().Num(), 1);
	TestEqual(TEXT("No spurious add"), Track->NumSectionAdded, 0);

	return true;
}


/**
 * These parameter key helpers create their section lazily. Routing them through the wrapper means
 * the track's own AddSection override runs, which is what sets SectionToKey once more than one
 * section is present.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneCustomPrimitiveDataTrackLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.CustomPrimitiveDataTrackAddKey",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneCustomPrimitiveDataTrackLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FTrackLifecycleFixture Fixture;
	UTestLifecycleCustomPrimitiveDataTrack* Track = Fixture.AddTrack<UTestLifecycleCustomPrimitiveDataTrack>();

	Track->AddScalarParameterKey(0, 0, 0, 1.f);

	TestEqual(TEXT("A section was created to hold the key"), Track->GetAllSections().Num(), 1);
	TestEqual(TEXT("Track observed the add"), Track->NumSectionAdded, 1);
	TestNull(TEXT("A lone section does not claim SectionToKey"), Track->GetSectionToKey());

	// A key on a second row creates another section, which now becomes the section to key.
	Track->ResetCounters();
	Track->AddScalarParameterKey(0, 0, 1, 2.f);

	TestEqual(TEXT("A second section was created"), Track->GetAllSections().Num(), 2);
	TestEqual(TEXT("Track observed the second add"), Track->NumSectionAdded, 1);
	TestEqual(TEXT("The new section claims SectionToKey"), Track->GetSectionToKey(), Track->GetAllSections()[1]);

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneComponentMaterialTrackLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.ComponentMaterialTrackAddKey",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneComponentMaterialTrackLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FTrackLifecycleFixture Fixture;
	UTestLifecycleComponentMaterialTrack* Track = Fixture.AddTrack<UTestLifecycleComponentMaterialTrack>();

	Track->AddScalarParameterKey(TEXT("Scalar"), 0, 0, 1.f);

	TestEqual(TEXT("A section was created to hold the key"), Track->GetAllSections().Num(), 1);
	TestEqual(TEXT("Track observed the add"), Track->NumSectionAdded, 1);
	TestNull(TEXT("A lone section does not claim SectionToKey"), Track->GetSectionToKey());

	Track->ResetCounters();
	Track->AddScalarParameterKey(TEXT("Scalar"), 0, 1, 2.f);

	TestEqual(TEXT("A second section was created"), Track->GetAllSections().Num(), 2);
	TestEqual(TEXT("Track observed the second add"), Track->NumSectionAdded, 1);
	TestEqual(TEXT("The new section claims SectionToKey"), Track->GetSectionToKey(), Track->GetAllSections()[1]);

	return true;
}


/**
 * RemoveAllAnimationData on the real engine tracks, with no test subclass involved. Every section
 * the track holds must receive the removal lifecycle exactly once.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneTrackRemoveAllLifecycleTest,
		"System.Engine.Sequencer.TrackSectionLifecycle.RemoveAllOnRealTracks",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneTrackRemoveAllLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	// Attach track
	{
		FTrackLifecycleFixture Fixture;
		UMovieScene3DAttachTrack* Track = Fixture.AddTrack<UMovieScene3DAttachTrack>();
		UMovieSceneSection* SectionOne = Track->AddConstraint(0, 100, NAME_None, NAME_None, FMovieSceneObjectBindingID());
		UMovieSceneSection* SectionTwo = Track->AddConstraint(200, 100, NAME_None, NAME_None, FMovieSceneObjectBindingID());
		TestNotNull(TEXT("Attach section one was created"), SectionOne);
		TestNotNull(TEXT("Attach section two was created"), SectionTwo);
		if (SectionOne == nullptr || SectionTwo == nullptr)
		{
			return false;
		}
		UTestTrackLifetimeDecoration& DecorationOne = Fixture.Decorate(*SectionOne);
		UTestTrackLifetimeDecoration& DecorationTwo = Fixture.Decorate(*SectionTwo);

		Track->RemoveAllAnimationData();

		TestEqual(TEXT("Attach section one destroyed once"), DecorationOne.NumDestroy, 1);
		TestEqual(TEXT("Attach section two destroyed once"), DecorationTwo.NumDestroy, 1);
		TestEqual(TEXT("Attach track is empty"), Track->GetAllSections().Num(), 0);
	}

	// Particle track
	{
		FTrackLifecycleFixture Fixture;
		UMovieSceneParticleTrack* Track = Fixture.AddTrack<UMovieSceneParticleTrack>();
		Track->AddNewSection(0);
		TestEqual(TEXT("Particle track has one section"), Track->GetAllSections().Num(), 1);
		if (Track->GetAllSections().Num() != 1 || Track->GetAllSections()[0] == nullptr)
		{
			return false;
		}
		UTestTrackLifetimeDecoration& Decoration = Fixture.Decorate(*Track->GetAllSections()[0]);

		Track->RemoveAllAnimationData();

		// UMovieSceneParticleTrack deliberately does not clear itself, so nothing should be torn down.
		TestEqual(TEXT("Particle track intentionally removes nothing"), Track->GetAllSections().Num(), 1);
		TestEqual(TEXT("Nothing was destroyed"), Decoration.NumDestroy, 0);
	}

	// Custom primitive data track
	{
		FTrackLifecycleFixture Fixture;
		UMovieSceneCustomPrimitiveDataTrack* Track = Fixture.AddTrack<UMovieSceneCustomPrimitiveDataTrack>();
		Track->AddScalarParameterKey(0, 0, 0, 1.f);
		Track->AddScalarParameterKey(0, 0, 1, 2.f);
		TestEqual(TEXT("CPD track has two sections"), Track->GetAllSections().Num(), 2);
		if (Track->GetAllSections().Num() != 2
			|| Track->GetAllSections()[0] == nullptr
			|| Track->GetAllSections()[1] == nullptr)
		{
			return false;
		}
		UTestTrackLifetimeDecoration& DecorationOne = Fixture.Decorate(*Track->GetAllSections()[0]);
		UTestTrackLifetimeDecoration& DecorationTwo = Fixture.Decorate(*Track->GetAllSections()[1]);

		Track->RemoveAllAnimationData();

		TestEqual(TEXT("CPD section one destroyed once"), DecorationOne.NumDestroy, 1);
		TestEqual(TEXT("CPD section two destroyed once"), DecorationTwo.NumDestroy, 1);
		TestEqual(TEXT("CPD track is empty"), Track->GetAllSections().Num(), 0);
		TestNull(TEXT("SectionToKey was cleared"), Track->GetSectionToKey());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
