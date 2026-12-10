// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/MovieSceneStitchMixerExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Sections/MovieSceneStitchAnimSection.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::MovieScene::Tests::StitchMixerScripting
{
	/** A mixer track bound to a possessable in a saved-path sequence, and a transient database to stitch from. */
	struct FFixture
	{
		FFixture()
		{
			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/StitchMixerScripting/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			const FGuid Binding = MovieScene->AddPossessable(TEXT("Stitch mixer test object"), UObject::StaticClass());
			Track.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding));
			Database.Reset(NewObject<UPoseSearchDatabase>(GetTransientPackage()));
			Package->SetDirtyFlag(false);
		}

		~FFixture()
		{
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Track;
		TStrongObjectPtr<UPoseSearchDatabase> Database;
	};

	/** Polls until Result completes or ten seconds pass, then runs Check. */
	void WhenComplete(FAutomationTestBase* Test, UAsyncFunctionResult* Result, TFunction<void()>&& Check)
	{
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		FTSTicker::GetCoreTicker().AddTicker(TEXT("StitchMixerScriptingTest"), 0.0f,
			[Test, StrongResult = TStrongObjectPtr<UAsyncFunctionResult>(Result), Check = MoveTemp(Check), Deadline](float)
		{
			const bool bTimedOut = FPlatformTime::Seconds() >= Deadline;
			if (!bTimedOut && !StrongResult->bIsComplete)
			{
				return true;
			}
			Test->TestFalse(TEXT("The result completes within ten seconds"), bTimedOut);
			Check();
			return false;
		});
	}
}

BEGIN_DEFINE_SPEC(FStitchMixerScriptingSpec, "AI.Sequencer.MovieSceneAnimMixerTools.Stitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FStitchMixerScriptingSpec)

void FStitchMixerScriptingSpec::Define()
{
	using namespace UE::MovieScene::Tests::StitchMixerScripting;

	LatentIt("adds a Stitch section to a layer set up as the layer's Stitch Animation menu sets it up", [this](const FDoneDelegate& Done)
	{
		const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
		UMovieSceneAnimMixerSectionAsyncResult* Result = UMovieSceneStitchMixerExtensions::AddStitchSectionAsync(
			Fixture->Track.Get(), 0, 30, Fixture->Database.Get());
		WhenComplete(this, Result, [this, Fixture, Result, Done]()
		{
			TestTrue(FString::Printf(TEXT("The add succeeds: '%s'"), *Result->Error), Result->Error.IsEmpty());
			UMovieSceneStitchAnimSection* Section = Cast<UMovieSceneStitchAnimSection>(Result->Value);
			if (!TestNotNull(TEXT("A Stitch section"), Section))
			{
				Done.Execute();
				return;
			}
			const UMovieScene* MovieScene = Fixture->Sequence->GetMovieScene();
			const FFrameNumber Start = FFrameRate::TransformTime(FFrameTime(30), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).FloorToFrame();
			TestEqual(TEXT("Stitches from the database"), Section->StitchDatabase.Get(), static_cast<UObject*>(Fixture->Database.Get()));
			TestEqual(TEXT("Starts at the display frame"), Section->GetInclusiveStartFrame(), Start);
			TestEqual(TEXT("Lasts three seconds"), Section->GetExclusiveEndFrame() - Start,
				FFrameNumber((int32)FMath::FloorToInt(UE::MovieScene::MixerStitchSectionDurationSeconds * MovieScene->GetTickResolution().AsDecimal())));
			const UMovieSceneRootMotionSettingsDecoration* RootMotion = Section->FindDecoration<UMovieSceneRootMotionSettingsDecoration>();
			if (TestNotNull(TEXT("Has root motion settings"), RootMotion))
			{
				TestEqual(TEXT("Root motion is in world space"), RootMotion->RootMotionSpace.GetDefault().Get((uint8)EMovieSceneRootMotionSpace::AnimationSpace),
					(uint8)EMovieSceneRootMotionSpace::WorldSpace);
			}
			const UMovieSceneAnimationMixerLayer* Layer = Fixture->Track->GetLayer(0);
			TestTrue(TEXT("The layer lists the section"), Layer && Layer->GetSections().Contains(Section));
			TestEqual(TEXT("On the layer's row"), Section->GetRowIndex(), 0);
			Done.Execute();
		});
	});

	It("refuses a missing database and placements the layer menu would not add", [this]()
	{
		FFixture Fixture;
		TestEqual(TEXT("Null database"),
			UMovieSceneStitchMixerExtensions::AddStitchSectionAsync(Fixture.Track.Get(), 0, 0, nullptr)->Error,
			FString(TEXT("AddStitchSection: the asset is null or invalid")));
		TestEqual(TEXT("Layer past the count"),
			UMovieSceneStitchMixerExtensions::AddStitchSectionAsync(Fixture.Track.Get(), 1, 0, Fixture.Database.Get())->Error,
			FString(TEXT("AddStitchSection: the layer index must be between zero and the layer count")));
		TestEqual(TEXT("Nothing added"), Fixture.Track->GetAllSections().Num(), 0);
	});
}

#endif
