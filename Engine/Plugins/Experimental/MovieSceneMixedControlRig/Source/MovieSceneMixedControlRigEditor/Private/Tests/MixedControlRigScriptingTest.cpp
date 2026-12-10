// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneMixedControlRigEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Ticker.h"
#include "ControlRig.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Rigs/FKControlRig.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tests/AnimMixerSequenceParityFixture.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::MovieScene::Tests::MixedControlRigScripting
{
	/** Polls until Result completes or ten seconds pass, then runs Check. */
	void WhenComplete(FAutomationTestBase* Test, UAsyncFunctionResult* Result, TFunction<void()>&& Check)
	{
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		FTSTicker::GetCoreTicker().AddTicker(TEXT("MixedControlRigScriptingTest"), 0.0f,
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

BEGIN_DEFINE_SPEC(FMixedControlRigScriptingSpec, "AI.Sequencer.MovieSceneAnimMixerTools.ControlRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FMixedControlRigScriptingSpec)

void FMixedControlRigScriptingSpec::Define()
{
	using namespace UE::MovieScene::Tests;
	using namespace UE::MovieScene::Tests::MixedControlRigScripting;

	LatentIt("adds a Control Rig as the child track of an empty layer", [this](const FDoneDelegate& Done)
	{
		const TSharedRef<FMixerSequenceFixture> Fixture = MakeShared<FMixerSequenceFixture>();
		if (!Fixture->Setup())
		{
			AddError(Fixture->FailureReason);
			Done.Execute();
			return;
		}
		UMovieSceneAnimMixerTrackAsyncResult* Result = UMovieSceneMixedControlRigEditorLibrary::AddControlRigToLayerAsync(
			Fixture->MixerTrack, 0, UFKControlRig::StaticClass(), true);
		WhenComplete(this, Result, [this, Fixture, Result, Done]()
		{
			TestTrue(FString::Printf(TEXT("The add succeeds: '%s'"), *Result->Error), Result->Error.IsEmpty());
			UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(Result->Value);
			if (TestNotNull(TEXT("A Control Rig track"), RigTrack))
			{
				const UMovieSceneAnimationMixerLayer* Layer = Fixture->MixerTrack->GetLayer(0);
				TestTrue(TEXT("The layer holds the rig track"), Layer && Layer->GetChildTrack() == RigTrack);
				TestTrue(TEXT("The track has an FK Control Rig"), RigTrack->GetControlRig() && RigTrack->GetControlRig()->IsA<UFKControlRig>());
				TestFalse(TEXT("The track has a section"), RigTrack->GetAllSections().IsEmpty());
			}
			Done.Execute();
		});
	});

	It("refuses a missing Control Rig class and a layer that is not empty", [this]()
	{
		FMixerSequenceFixture Fixture;
		if (!Fixture.Setup())
		{
			AddError(Fixture.FailureReason);
			return;
		}
		Fixture.AddAnimationLayer(MakeTestAnimSequence(Fixture.GetSkeleton(), 1.0f, 0), 0, 1.0f);
		TestEqual(TEXT("A layer with sections"),
			UMovieSceneMixedControlRigEditorLibrary::AddControlRigToLayerAsync(Fixture.MixerTrack, 0, UFKControlRig::StaticClass(), true)->Error,
			FString(TEXT("AddControlRigToLayer: the layer is not empty, and a child track occupies the whole layer")));
		TestEqual(TEXT("No Control Rig class"),
			UMovieSceneMixedControlRigEditorLibrary::AddControlRigToLayerAsync(Fixture.MixerTrack, 1, nullptr, true)->Error,
			FString(TEXT("AddControlRigToLayer: the Control Rig class must be a nonabstract Control Rig")));
		TestEqual(TEXT("No layer appended"), Fixture.MixerTrack->GetLayers().Num(), 1);
	});
}

#endif
