// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/AnimGenOfflineMixerExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::AnimGenOffline::Tests::MixerScripting
{
	/** A mixer track bound to a possessable in a named package sequence. */
	struct FFixture
	{
		FFixture()
		{
			const FString FolderPath = FString::Printf(TEXT("/Temp/AnimGenOfflineTests/MixerScripting/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			const FGuid Binding = MovieScene->AddPossessable(TEXT("Generated animation mixer test object"), UObject::StaticClass());
			Track.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding));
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
	};

	/** Polls until Result completes or ten seconds pass, then runs Check. */
	void WhenComplete(FAutomationTestBase* Test, UAsyncFunctionResult* Result, TFunction<void()>&& Check)
	{
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		FTSTicker::GetCoreTicker().AddTicker(TEXT("AnimGenOfflineMixerScriptingTest"), 0.0f,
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

BEGIN_DEFINE_SPEC(FAnimGenOfflineMixerScriptingSpec, "Animation.AnimGenOffline.Core.Scripting.MixerSection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FAnimGenOfflineMixerScriptingSpec)

void FAnimGenOfflineMixerScriptingSpec::Define()
{
	using namespace UE::AnimGenOffline::Tests::MixerScripting;

	LatentIt("AddWithExplicitGenerator", [this](const FDoneDelegate& Done)
	{
		const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
		UMovieSceneAnimMixerSectionAsyncResult* Result = UAnimGenOfflineMixerExtensions::AddGeneratedAnimationSectionAsync(
			Fixture->Track.Get(), 0, 15, UAnimGenOfflineRegressionGenerator::StaticClass());
		WhenComplete(this, Result, [this, Fixture, Result, Done]()
		{
			TestTrue(FString::Printf(TEXT("The add succeeds: '%s'"), *Result->Error), Result->Error.IsEmpty());
			UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(Result->Value);
			if (!TestNotNull(TEXT("A Generated Animation section"), Section))
			{
				Done.Execute();
				return;
			}
			const UMovieScene* MovieScene = Fixture->Sequence->GetMovieScene();
			const FFrameNumber Start = FFrameRate::TransformTime(FFrameTime(15), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).FloorToFrame();
			TestEqual(TEXT("Starts at the display frame"), Section->GetInclusiveStartFrame(), Start);
			TestEqual(TEXT("Lasts the default generator section duration"), Section->GetExclusiveEndFrame() - Start,
				MovieScene->GetTickResolution().AsFrameNumber(UE::AnimGenOffline::DefaultGeneratorSectionDurationSeconds));
			const UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
			TestTrue(TEXT("Has a pose generator of the given class"), Generator && Generator->GetClass() == UAnimGenOfflineRegressionGenerator::StaticClass());
			TestTrue(TEXT("The section owns its pose generator"), Generator && Generator->GetOuter() == Section);
			const UMovieSceneAnimationMixerLayer* Layer = Fixture->Track->GetLayer(0);
			TestTrue(TEXT("The layer lists the section"), Layer && Layer->GetSections().Contains(Section));
			Done.Execute();
		});
	});

	LatentIt("AddWithDefaultGenerator", [this](const FDoneDelegate& Done)
	{
		const TSharedRef<FFixture> Fixture = MakeShared<FFixture>();
		UMovieSceneAnimMixerSectionAsyncResult* Result = UAnimGenOfflineMixerExtensions::AddGeneratedAnimationSectionAsync(
			Fixture->Track.Get(), 0, 0, nullptr);
		WhenComplete(this, Result, [this, Fixture, Result, Done]()
		{
			TestTrue(FString::Printf(TEXT("The add succeeds: '%s'"), *Result->Error), Result->Error.IsEmpty());
			UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(Result->Value);
			if (TestNotNull(TEXT("A Generated Animation section"), Section))
			{
				const UAnimGenOfflinePoseGenerator* Expected = UE::AnimGenOffline::FAnimGenOfflineModule::CreateDefaultPoseGenerator(GetTransientPackage());
				const UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
				TestEqual(TEXT("Has the default pose generator"), Generator ? Generator->GetClass() : nullptr, Expected ? Expected->GetClass() : nullptr);
			}
			Done.Execute();
		});
	});

	It("RejectInvalidGeneratorAndLayer", [this]()
	{
		FFixture Fixture;
		TestEqual(TEXT("Abstract pose generator class"),
			UAnimGenOfflineMixerExtensions::AddGeneratedAnimationSectionAsync(Fixture.Track.Get(), 0, 0, UAnimGenOfflinePoseGenerator::StaticClass())->Error,
			FString(TEXT("AddGeneratedAnimationSection: the pose generator class AnimGenOfflinePoseGenerator cannot be instanced")));
		TestEqual(TEXT("Layer past the count"),
			UAnimGenOfflineMixerExtensions::AddGeneratedAnimationSectionAsync(Fixture.Track.Get(), 1, 0, nullptr)->Error,
			FString(TEXT("AddGeneratedAnimationSection: the layer index must be between zero and the layer count")));
		TestEqual(TEXT("Nothing added"), Fixture.Track->GetAllSections().Num(), 0);
	});
}

#endif
