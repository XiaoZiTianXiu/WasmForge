// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTestObjects.h"
#include "MovieSceneTrack.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieScene::Test
{

/**
 * Builds a well-formed sequence/movie scene/track hierarchy. The decoration callbacks are only
 * dispatched when a UMovieScene is reachable from the outer chain, so tests that do not build one
 * would pass no matter what the wrappers do.
 */
struct FSectionLifecycleFixture
{
	FSectionLifecycleFixture(UClass* TrackClass = UTestSectionLifecycleTrack::StaticClass())
	{
		Sequence = NewObject<UTestMovieSceneSequence>(GetTransientPackage());
		MovieScene = Sequence->GetMovieScene();
		Track = Cast<UTestSectionLifecycleTrack>(MovieScene->AddTrack(TrackClass));
	}

	/** A section owned by the track, carrying a counting decoration with its counters zeroed. */
	UMovieSceneSection* MakeSection()
	{
		UMovieSceneSection* Section = NewObject<UTestMovieSceneSection>(Track, NAME_None, RF_Transactional);
		UTestMovieSceneLifetimeDecoration* Decoration = Section->GetOrCreateDecoration<UTestMovieSceneLifetimeDecoration>();
		Decoration->ResetCounters();
		Decorations.Add(Section, Decoration);
		return Section;
	}

	UTestMovieSceneLifetimeDecoration* GetDecoration(UMovieSceneSection* Section) const
	{
		return Decorations.FindRef(Section);
	}

	void ResetCounters()
	{
		Track->ResetCounters();
		for (const TPair<UMovieSceneSection*, UTestMovieSceneLifetimeDecoration*>& Pair : Decorations)
		{
			Pair.Value->ResetCounters();
		}
	}

	UTestMovieSceneSequence* Sequence = nullptr;
	UMovieScene* MovieScene = nullptr;
	UTestSectionLifecycleTrack* Track = nullptr;
	TMap<UMovieSceneSection*, UTestMovieSceneLifetimeDecoration*> Decorations;
};

} // namespace UE::MovieScene::Test


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleAddTest,
		"System.Engine.Sequencer.SectionLifecycle.Add",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleAddTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture;
	UMovieSceneSection* Section = Fixture.MakeSection();

	Fixture.Track->UMovieSceneTrack::AddSection(*Section);

	UTestMovieSceneLifetimeDecoration* Decoration = Fixture.GetDecoration(Section);
	TestEqual(TEXT("Decoration was reconstructed once"), Decoration->NumReconstruct, 1);
	TestEqual(TEXT("Decoration was not destroyed"), Decoration->NumDestroy, 0);
	TestEqual(TEXT("Track observed one section added"), Fixture.Track->NumSectionAdded, 1);
	TestEqual(TEXT("Track observed no section removed"), Fixture.Track->NumSectionRemoved, 0);
	TestTrue(TEXT("Section is on the track"), Fixture.Track->HasSection(*Section));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleRemoveTest,
		"System.Engine.Sequencer.SectionLifecycle.Remove",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleRemoveTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture;
	UMovieSceneSection* Section = Fixture.MakeSection();
	Fixture.Track->UMovieSceneTrack::AddSection(*Section);
	Fixture.ResetCounters();

	Fixture.Track->UMovieSceneTrack::RemoveSection(*Section);

	UTestMovieSceneLifetimeDecoration* Decoration = Fixture.GetDecoration(Section);
	TestEqual(TEXT("Decoration was destroyed once"), Decoration->NumDestroy, 1);
	TestEqual(TEXT("Decoration was not reconstructed"), Decoration->NumReconstruct, 0);
	TestEqual(TEXT("Track observed one section removed"), Fixture.Track->NumSectionRemoved, 1);
	TestFalse(TEXT("Section is off the track"), Fixture.Track->HasSection(*Section));

	return true;
}


/**
 * RemoveSectionAt used to run OnRemovedFromTrack but skip OnSectionRemovedImpl, so removing by
 * index behaved differently to removing by pointer.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleRemoveAtTest,
		"System.Engine.Sequencer.SectionLifecycle.RemoveAt",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleRemoveAtTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture;
	UMovieSceneSection* SectionOne = Fixture.MakeSection();
	UMovieSceneSection* SectionTwo = Fixture.MakeSection();
	Fixture.Track->UMovieSceneTrack::AddSection(*SectionOne);
	Fixture.Track->UMovieSceneTrack::AddSection(*SectionTwo);
	Fixture.ResetCounters();

	Fixture.Track->UMovieSceneTrack::RemoveSectionAt(0);

	TestEqual(TEXT("Removed section was destroyed once"), Fixture.GetDecoration(SectionOne)->NumDestroy, 1);
	TestEqual(TEXT("Remaining section was not destroyed"), Fixture.GetDecoration(SectionTwo)->NumDestroy, 0);
	TestEqual(TEXT("Track observed one section removed"), Fixture.Track->NumSectionRemoved, 1);
	TestFalse(TEXT("Removed section is off the track"), Fixture.Track->HasSection(*SectionOne));
	TestTrue(TEXT("Remaining section is still on the track"), Fixture.Track->HasSection(*SectionTwo));

	// Out of range indices must not dispatch anything.
	Fixture.ResetCounters();
	Fixture.Track->UMovieSceneTrack::RemoveSectionAt(17);
	TestEqual(TEXT("Out of range index removed nothing"), Fixture.Track->NumSectionRemoved, 0);
	TestEqual(TEXT("Out of range index destroyed nothing"), Fixture.GetDecoration(SectionTwo)->NumDestroy, 0);

	return true;
}


/** Every section on the track must receive the removal lifecycle exactly once when it is cleared. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleRemoveAllTest,
		"System.Engine.Sequencer.SectionLifecycle.RemoveAll",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleRemoveAllTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture;
	TArray<UMovieSceneSection*> Sections;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		UMovieSceneSection* Section = Fixture.MakeSection();
		Fixture.Track->UMovieSceneTrack::AddSection(*Section);
		Sections.Add(Section);
	}
	Fixture.ResetCounters();

	Fixture.Track->RemoveAllAnimationData();

	for (UMovieSceneSection* Section : Sections)
	{
		TestEqual(TEXT("Each section was destroyed exactly once"), Fixture.GetDecoration(Section)->NumDestroy, 1);
	}
	TestEqual(TEXT("Track observed one removal per section"), Fixture.Track->NumSectionRemoved, Sections.Num());
	TestTrue(TEXT("Track is empty"), Fixture.Track->IsEmpty());

	return true;
}


/**
 * A track that clears itself by looping the public wrapper must not also be given
 * NotifyAllSectionsRemoved, or every section is torn down twice.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleNoDoubleFireTest,
		"System.Engine.Sequencer.SectionLifecycle.RemoveAllNoDoubleFire",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleNoDoubleFireTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture(UTestWrapperClearLifecycleTrack::StaticClass());
	TArray<UMovieSceneSection*> Sections;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UMovieSceneSection* Section = Fixture.MakeSection();
		Fixture.Track->UMovieSceneTrack::AddSection(*Section);
		Sections.Add(Section);
	}
	Fixture.ResetCounters();

	Fixture.Track->RemoveAllAnimationData();

	for (UMovieSceneSection* Section : Sections)
	{
		TestEqual(TEXT("Each section was destroyed exactly once, not twice"), Fixture.GetDecoration(Section)->NumDestroy, 1);
	}
	TestEqual(TEXT("Track observed one removal per section, not two"), Fixture.Track->NumSectionRemoved, Sections.Num());
	TestTrue(TEXT("Track is empty"), Fixture.Track->IsEmpty());

	return true;
}


/**
 * A derived track's override of the protected virtual name-hides the public wrapper, so an
 * unqualified call through a derived-typed pointer would bind to the raw virtual and skip the
 * lifecycle. Calls through the base type must always run it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleBaseTypedCallTest,
		"System.Engine.Sequencer.SectionLifecycle.BaseTypedCall",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleBaseTypedCallTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture;
	UMovieSceneSection* Section = Fixture.MakeSection();

	UMovieSceneTrack* BaseTrack = Fixture.Track;
	BaseTrack->AddSection(*Section);

	TestEqual(TEXT("Add through the base type reconstructed once"), Fixture.GetDecoration(Section)->NumReconstruct, 1);
	TestEqual(TEXT("Add through the base type notified the track once"), Fixture.Track->NumSectionAdded, 1);

	Fixture.ResetCounters();
	BaseTrack->RemoveSection(*Section);

	TestEqual(TEXT("Remove through the base type destroyed once"), Fixture.GetDecoration(Section)->NumDestroy, 1);
	TestEqual(TEXT("Remove through the base type notified the track once"), Fixture.Track->NumSectionRemoved, 1);

	return true;
}


/**
 * A bulk clear must not notify a section that an earlier callback already removed. Reentrant
 * removal is real: UMovieSceneAnimationMixerTrack::OnSectionRemovedImpl cascades through the
 * transition sections related to the section being removed and takes them off the track too.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleReentrantRemovalTest,
		"System.Engine.Sequencer.SectionLifecycle.RemoveAllWithCascade",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleReentrantRemovalTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture(UTestCascadingLifecycleTrack::StaticClass());
	UTestCascadingLifecycleTrack* Track = CastChecked<UTestCascadingLifecycleTrack>(Fixture.Track);

	UMovieSceneSection* Primary = Fixture.MakeSection();
	UMovieSceneSection* Dependent = Fixture.MakeSection();
	Track->UMovieSceneTrack::AddSection(*Primary);
	Track->UMovieSceneTrack::AddSection(*Dependent);
	Track->Dependents.Add(Primary, Dependent);
	Fixture.ResetCounters();

	Track->RemoveAllAnimationData();

	TestEqual(TEXT("Primary section was destroyed once"), Fixture.GetDecoration(Primary)->NumDestroy, 1);
	TestEqual(TEXT("Cascade removed section was destroyed once, not twice"), Fixture.GetDecoration(Dependent)->NumDestroy, 1);
	TestEqual(TEXT("Track observed one removal per section, not three"), Track->NumSectionRemoved, 2);
	TestTrue(TEXT("Track is empty"), Track->IsEmpty());

	return true;
}


/** An add followed by a remove must leave the decoration balanced, with no leaked registration. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneSectionLifecycleBalancedTest,
		"System.Engine.Sequencer.SectionLifecycle.Balanced",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneSectionLifecycleBalancedTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FSectionLifecycleFixture Fixture;
	UMovieSceneSection* Section = Fixture.MakeSection();
	UTestMovieSceneLifetimeDecoration* Decoration = Fixture.GetDecoration(Section);

	for (int32 Index = 0; Index < 3; ++Index)
	{
		Fixture.Track->UMovieSceneTrack::AddSection(*Section);
		Fixture.Track->UMovieSceneTrack::RemoveSection(*Section);
	}

	TestEqual(TEXT("One reconstruct per add"), Decoration->NumReconstruct, 3);
	TestEqual(TEXT("One destroy per remove"), Decoration->NumDestroy, 3);
	TestEqual(TEXT("Track saw three adds"), Fixture.Track->NumSectionAdded, 3);
	TestEqual(TEXT("Track saw three removes"), Fixture.Track->NumSectionRemoved, 3);
	TestTrue(TEXT("Track is empty"), Fixture.Track->IsEmpty());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
