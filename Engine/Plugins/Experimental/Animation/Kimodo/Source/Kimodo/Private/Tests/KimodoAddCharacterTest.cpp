// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineTestFixtures.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "KimodoPoseGenerator.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Tests/AutomationCommon.h"

// 1. Add a character with Kimodo defaults and all optional features and wait for the authoring rig to bind.
// 2. Verify the actor, generator section, spline, transform track, layered rig, and target channels.
// 3. Verify Sequencer ready target metadata, advertised support, and a bone mapping for every effector, then close the sequence.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoAddCharacterTest, "Animation.AnimGenOffline.Kimodo.Sequencer.AddCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoAddCharacterTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;

	const TSharedRef<FAnimGenOfflineTestLevelSequence> TestSequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_KimodoAddCharacter"));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), TestSequence->IsOpen()))
	{
		return false;
	}

	// The dialog seeds the mesh and the rig from the generator's class defaults, so this mirrors confirming it
	// with Kimodo selected and every feature checked.
	const UKimodoPoseGenerator* DefaultGenerator = GetDefault<UKimodoPoseGenerator>();
	FAnimGenOfflineAddCharacterOptions Options;
	Options.PoseGeneratorClass = UKimodoPoseGenerator::StaticClass();
	Options.SkeletalMeshPath = DefaultGenerator->GetGenerationSkeletalMeshPath();
	Options.ControlRigAssetPath = DefaultGenerator->GetControlRigAssetPath();
	Options.bCreateSpline = true;
	Options.bAddTransformTrack = true;
	Options.bSetupLayeredControlRig = true;

	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
	if (!TestTrue(TEXT("Add Character succeeds"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)))
	{
		return false;
	}
	TestTrue(TEXT("Add Character reports a complete character"), Creation.IsValid());

	UMovieScene* MovieScene = TestSequence->GetMovieScene();
	const TSharedPtr<ISequencer> Sequencer = TestSequence->GetSequencer();
	if (!MovieScene || !Sequencer.IsValid())
	{
		AddError(TEXT("The level sequence or its Sequencer went away during Add Character."));
		return false;
	}

	FString Error;
	if (!FAnimGenOfflineCharacterChecks::CheckMainActor(Creation, Options.SkeletalMeshPath, Error))
	{
		AddError(Error);
	}
	if (!FAnimGenOfflineCharacterChecks::CheckGeneratorSection(Creation, UKimodoPoseGenerator::StaticClass(), Error))
	{
		AddError(Error);
	}
	if (!FAnimGenOfflineCharacterChecks::CheckTransformTrack(*MovieScene, Creation.MainActorBinding, true, Error))
	{
		AddError(Error);
	}
	if (!FAnimGenOfflineCharacterChecks::CheckSpline(*MovieScene, Creation, true, Error))
	{
		AddError(Error);
	}

	// The rig binds and builds its controls through deferred Sequencer work, so the check polls until it passes
	// or the deadline runs out. The closed editor gets a frame to go away for the tests after this one.
	const FGuid MainActorBinding = Creation.MainActorBinding;
	const FSoftObjectPath ExpectedRigAssetPath = Options.ControlRigAssetPath;
	const double ControlRigDeadline = FPlatformTime::Seconds() + 10.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, TestSequence, MainActorBinding, ExpectedRigAssetPath, ControlRigDeadline]()
		{
			const TSharedPtr<ISequencer> LateSequencer = TestSequence->GetSequencer();
			if (!LateSequencer.IsValid())
			{
				AddError(TEXT("The Sequencer went away before the Control Rig check."));
				TestSequence->Close();
				return true;
			}
			FString LateError;
			if (FAnimGenOfflineCharacterChecks::CheckControlRig(*LateSequencer, MainActorBinding, true, ExpectedRigAssetPath, LateError))
			{
				TestSequence->Close();
				return true;
			}
			if (FPlatformTime::Seconds() < ControlRigDeadline)
			{
				return false;
			}
			AddError(LateError);
			TestSequence->Close();
			return true;
		}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.2f));

	UAnimGenOfflineGeneratorSection* GeneratorSection = Creation.GeneratorSection.Get();
	UKimodoPoseGenerator* KimodoGenerator = GeneratorSection ? Cast<UKimodoPoseGenerator>(GeneratorSection->GetPoseGenerator()) : nullptr;
	if (!GeneratorSection || !KimodoGenerator)
	{
		// Already reported by the generator section check.
		return true;
	}

	static const FName ExpectedChannelNames[] =
	{
		FName("Weight"),
		FName("AnimDescriptionChannel"),
		FName("TargetPoseChannel"),
		FName("TargetTransformChannel"),
		FName("LeftHandTargetChannel"),
		FName("RightHandTargetChannel"),
		FName("LeftFootTargetChannel"),
		FName("RightFootTargetChannel"),
		FName("HipsTargetChannel"),
	};
	if (!FAnimGenOfflineCharacterChecks::CheckSectionChannels(*GeneratorSection, ExpectedChannelNames, Error))
	{
		AddError(Error);
	}

	TestTrue(TEXT("Kimodo supports target poses"), KimodoGenerator->GetSupportsTargetPoses());
	TestTrue(TEXT("Kimodo supports end effector targets"), KimodoGenerator->GetSupportsEndEffectorTargets());

	// The channels the generator hands out must be the ones the section exposes, or keys land in a channel
	// Sequencer never shows.
	const FMovieSceneChannelProxy& ChannelProxy = GeneratorSection->GetChannelProxy();
	struct FPoseTargetChannelMetaDataCase
	{
		FName ChannelName;
		const TCHAR* ExpectedDisplayText;
		uint32 ExpectedSortOrder;
	};

	const FPoseTargetChannelMetaDataCase PoseTargetChannelMetaDataCases[] =
	{
		{ FName("TargetPoseChannel"), TEXT("Full Body"), 0 },
		{ FName("HipsTargetChannel"), TEXT("Hips"), 1 },
		{ FName("LeftHandTargetChannel"), TEXT("Left Hand"), 2 },
		{ FName("RightHandTargetChannel"), TEXT("Right Hand"), 3 },
		{ FName("LeftFootTargetChannel"), TEXT("Left Foot"), 4 },
		{ FName("RightFootTargetChannel"), TEXT("Right Foot"), 5 },
	};

	const TArrayView<const FMovieSceneChannelMetaData> AudioChannelMetaData = ChannelProxy.GetMetaData<FMovieSceneAudioTriggerChannel>();
	for (const FPoseTargetChannelMetaDataCase& MetaDataCase : PoseTargetChannelMetaDataCases)
	{
		const FMovieSceneChannelMetaData* MatchingMetaData = nullptr;
		for (const FMovieSceneChannelMetaData& CandidateMetaData : AudioChannelMetaData)
		{
			if (CandidateMetaData.Name == MetaDataCase.ChannelName)
			{
				MatchingMetaData = &CandidateMetaData;
				break;
			}
		}

		if (!MatchingMetaData)
		{
			AddError(FString::Printf(TEXT("The section exposes no pose target metadata named '%s'."), *MetaDataCase.ChannelName.ToString()));
			continue;
		}

		TestEqual(FString::Printf(TEXT("The '%s' pose target display text"), *MetaDataCase.ChannelName.ToString()),
			MatchingMetaData->DisplayText.ToString(), FString(MetaDataCase.ExpectedDisplayText));
		TestEqual(FString::Printf(TEXT("The '%s' pose target group"), *MetaDataCase.ChannelName.ToString()),
			MatchingMetaData->Group.ToString(), FString(TEXT("Pose Targets")));
		TestEqual(FString::Printf(TEXT("The '%s' pose target sort order"), *MetaDataCase.ChannelName.ToString()),
			MatchingMetaData->SortOrder, MetaDataCase.ExpectedSortOrder);
		TestFalse(FString::Printf(TEXT("The '%s' pose target collapses to the track"), *MetaDataCase.ChannelName.ToString()),
			MatchingMetaData->bCanCollapseToTrack);
	}

	const FMovieSceneChannel* TargetPoseChannel = KimodoGenerator->GetTargetPoseChannel();
	TestTrue(TEXT("The target pose channel is the section's Target Pose channel"),
		TargetPoseChannel && TargetPoseChannel == ChannelProxy.GetChannelByName(FName("TargetPoseChannel")).Get());
	const FMovieSceneChannel* TargetTransformChannel = KimodoGenerator->GetTargetTransformChannel();
	TestTrue(TEXT("The target transform channel is the section's Target Transform channel"),
		TargetTransformChannel && TargetTransformChannel == ChannelProxy.GetChannelByName(FName("TargetTransformChannel")).Get());

	struct FEffectorChannelCase
	{
		EAnimGenOfflineEffector Effector;
		FName ChannelName;
	};
	const FEffectorChannelCase EffectorCases[] =
	{
		{ EAnimGenOfflineEffector::LeftHand, FName("LeftHandTargetChannel") },
		{ EAnimGenOfflineEffector::RightHand, FName("RightHandTargetChannel") },
		{ EAnimGenOfflineEffector::LeftFoot, FName("LeftFootTargetChannel") },
		{ EAnimGenOfflineEffector::RightFoot, FName("RightFootTargetChannel") },
		{ EAnimGenOfflineEffector::Hips, FName("HipsTargetChannel") },
	};
	for (const FEffectorChannelCase& EffectorCase : EffectorCases)
	{
		const FMovieSceneChannel* EffectorChannel = KimodoGenerator->GetEffectorTargetChannel(EffectorCase.Effector);
		if (!EffectorChannel)
		{
			AddError(FString::Printf(TEXT("Kimodo hands out no end effector channel for '%s'."), *EffectorCase.ChannelName.ToString()));
			continue;
		}
		TestTrue(FString::Printf(TEXT("The '%s' effector channel is the section's channel"), *EffectorCase.ChannelName.ToString()),
			EffectorChannel == ChannelProxy.GetChannelByName(EffectorCase.ChannelName).Get());
		TestTrue(FString::Printf(TEXT("The '%s' effector names a bone"), *EffectorCase.ChannelName.ToString()),
			!KimodoGenerator->GetEffectorBoneName(EffectorCase.Effector).IsNone());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
