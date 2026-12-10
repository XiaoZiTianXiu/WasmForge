// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"

void UAnimGenOfflineRegressionGenerator::AnalyzeWarnings(const UAnimGenOfflineGeneratorSection& Section,
	TArray<FAnimGenOfflineGenerationWarning>& OutWarnings) const
{
	++NumWarningAnalyses;
	if (bTestWarning)
	{
		OutWarnings.Add({FName("Test.Warning"), FText::FromString(TEXT("Test generation warning")), bBlockGeneration});
	}
}

bool UAnimGenOfflineRegressionGenerator::GetSupportsTargetPoses() const
{
	return true;
}

FMovieSceneAudioTriggerChannel* UAnimGenOfflineRegressionGenerator::GetTargetPoseChannel()
{
	return &TargetPoseChannel;
}

void UAnimGenOfflineRegressionGenerator::RegisterChannels(FMovieSceneChannelProxyData& Channels)
{
	Channels.Add(TargetPoseChannel, FMovieSceneChannelMetaData("TargetPoseChannel", FText::FromString(TEXT("Target Pose"))),
		TMovieSceneExternalValue<bool>());
}

FSoftObjectPath UAnimGenOfflineRegressionGenerator::GetGenerationSkeletalMeshPath() const
{
	return FSoftObjectPath(TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny"));
}

FSoftObjectPath UAnimGenOfflineRegressionGenerator::GetControlRigAssetPath() const
{
	if (!TestControlRigAssetPath.IsNull())
	{
		return TestControlRigAssetPath;
	}
	return FSoftObjectPath(TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Rigs/CR_Mannequin_Body.CR_Mannequin_Body"));
}

UAnimGenOfflinePoseGeneratorEditor* UAnimGenOfflineRegressionEditor::MakeInstance(UObject* Outer)
{
	return NewObject<UAnimGenOfflineRegressionEditor>(Outer);
}

bool UAnimGenOfflineRegressionEditor::SupportsAsyncGeneration() const
{
	return true;
}

bool UAnimGenOfflineRegressionEditor::CanStartGeneration(bool bInteractive)
{
	return true;
}

bool UAnimGenOfflineRegressionEditor::GatherInputs(UAnimGenOfflineGeneratorSection& Section,
	const FReferenceSkeleton& RefSkeleton, ISequencer& Sequencer, FAnimGenOfflineInferenceInput& OutInput, bool bCanReuseTrajectory)
{
	const UAnimGenOfflineRegressionGenerator* Generator = CastChecked<UAnimGenOfflineRegressionGenerator>(GetPoseGenerator());
	OutInput.NumFramesToGenerate = Generator->NumTestFrames;
	OutInput.ModelFrameRate = 30;
	OutInput.NumVariations = Generator->NumTestVariations;
	OutInput.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
	OutInput.StringParams.Add(TEXT("test_mode"), Generator->WorkerMode);
	OutInput.IntParams.Add(TEXT("random_seed"), 42);
	OutInput.RootTrajectoryTransforms.Init(FTransform::Identity, Generator->NumTestFrames);
	return true;
}

void UAnimGenOfflineRegressionEditor::GetInferenceWorkerConfig(FString& OutScriptPath, TArray<FString>& OutPythonPaths) const
{
	OutScriptPath.Reset();
	OutPythonPaths.Reset();
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AnimGenOffline"));
	IPlugin* PluginPtr = Plugin.Get();
	if (PluginPtr == nullptr)
	{
		return;
	}
	OutScriptPath = PluginPtr->GetBaseDir() / TEXT("Scripts/Tests/animgenoffline_test_worker.py");
}

int32 UAnimGenOfflineRegressionEditor::FinalizeFrameData(UAnimGenOfflineGeneratorSection& Section,
	const FReferenceSkeleton& RefSkeleton, const FAnimGenOfflineInferenceInput& Input,
	const FAnimGenOfflineInferenceOutput& Output, FAnimGenOfflineFrameData& OutFrameData)
{
	++NumFinalized;
	++CastChecked<UAnimGenOfflineRegressionGenerator>(GetPoseGenerator())->NumFinalized;
	if (Output.ResultCode != 0 || Output.NumFrames < 1 || Output.PositionValues.Num() != Output.NumFrames * 3)
	{
		return -1;
	}
	TArray<FName> BoneNames;
	BoneNames.Reserve(RefSkeleton.GetNum());
	for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
	{
		BoneNames.Add(RefSkeleton.GetBoneName(BoneIndex));
	}
	OutFrameData = FAnimGenOfflineFrameData(Output.NumFrames, BoneNames, FFrameRate(Output.FrameRate, 1));
	for (int32 FrameIndex = 0; FrameIndex < Output.NumFrames; ++FrameIndex)
	{
		for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
		{
			FTransform Transform = RefSkeleton.GetRefBonePose()[BoneIndex];
			if (BoneIndex == 0)
			{
				Transform.SetTranslation(FVector(Output.PositionValues[FrameIndex * 3], 0.0, 0.0));
			}
			OutFrameData.SetBoneTransform(FrameIndex, BoneIndex, Transform);
		}
	}
	OutFrameData.SetTrajectoryTransforms(Input.RootTrajectoryTransforms);
	return 0;
}
