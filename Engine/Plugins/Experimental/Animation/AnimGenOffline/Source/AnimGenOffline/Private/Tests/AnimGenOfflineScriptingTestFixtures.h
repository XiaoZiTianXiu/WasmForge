// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Engine/SkeletalMesh.h"
#include "Math/Vector.h"
#include "StructUtils/InstancedStruct.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Dom/JsonObject.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "ReferenceSkeleton.h"
#include "Templates/Function.h"
#include "Tests/AnimGenOfflineMovementSourceTest.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPtr.h"
#include "AnimGenOfflineScriptingTestFixtures.generated.h"

/** A struct property for the scripting tests, with a number that has a range, an object reference and a name. */
USTRUCT()
struct FAnimGenOfflineScriptingTestStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Weight = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UObject> Reference;

	UPROPERTY(EditAnywhere, Category = "Test")
	FName Label;
};

/** A test generator with every kind of target the scripting functions author: full body, the five effectors, target transforms
 * and a text channel. Its properties cover the cases of the generic property import. */
UCLASS(Hidden, Transient, DisplayName = "Scripting Test")
class UAnimGenOfflineScriptingTestGenerator : public UAnimGenOfflineMovementSourceTestGenerator
{
	GENERATED_BODY()

public:
	virtual bool GetSupportsEndEffectorTargets() const override
	{
		return true;
	}

	virtual FMovieSceneAudioTriggerChannel* GetEffectorTargetChannel(EAnimGenOfflineEffector Effector) override
	{
		switch (Effector)
		{
		case EAnimGenOfflineEffector::LeftHand:
			return &LeftHandChannel;
		case EAnimGenOfflineEffector::RightHand:
			return &RightHandChannel;
		case EAnimGenOfflineEffector::LeftFoot:
			return &LeftFootChannel;
		case EAnimGenOfflineEffector::RightFoot:
			return &RightFootChannel;
		case EAnimGenOfflineEffector::Hips:
			return &HipsChannel;
		default:
			return nullptr;
		}
	}

	virtual FName GetEffectorBoneName(EAnimGenOfflineEffector Effector) const override
	{
		switch (Effector)
		{
		case EAnimGenOfflineEffector::LeftHand:
			return FName("hand_l");
		case EAnimGenOfflineEffector::RightHand:
			return FName("hand_r");
		case EAnimGenOfflineEffector::LeftFoot:
			return FName("foot_l");
		case EAnimGenOfflineEffector::RightFoot:
			return FName("foot_r");
		case EAnimGenOfflineEffector::Hips:
			return FName("pelvis");
		default:
			return NAME_None;
		}
	}

	virtual FVector GetModelFacingAxis() const override
	{
		return TestFacingAxis;
	}

	virtual void GetPoseTargetChannels(TArray<FAnimGenOfflinePoseTargetChannel>& OutChannels) override
	{
		Super::GetPoseTargetChannels(OutChannels);
		if (bTestExtraPoseTargetChannel)
		{
			OutChannels.Add({FName("TestExtra"), &ExtraPoseTargetChannel});
		}
	}

	int32 GetNumTestExtraPoseTargetKeys() const
	{
		return ExtraPoseTargetChannel.GetNumKeys();
	}

	virtual void RegisterChannels(FMovieSceneChannelProxyData& Channels) override
	{
		Super::RegisterChannels(Channels);
		Channels.Add(LeftHandChannel, FMovieSceneChannelMetaData("LeftHandChannel", FText::FromString(TEXT("Left Hand"))), TMovieSceneExternalValue<bool>());
		Channels.Add(RightHandChannel, FMovieSceneChannelMetaData("RightHandChannel", FText::FromString(TEXT("Right Hand"))), TMovieSceneExternalValue<bool>());
		Channels.Add(LeftFootChannel, FMovieSceneChannelMetaData("LeftFootChannel", FText::FromString(TEXT("Left Foot"))), TMovieSceneExternalValue<bool>());
		Channels.Add(RightFootChannel, FMovieSceneChannelMetaData("RightFootChannel", FText::FromString(TEXT("Right Foot"))), TMovieSceneExternalValue<bool>());
		Channels.Add(HipsChannel, FMovieSceneChannelMetaData("HipsChannel", FText::FromString(TEXT("Hips"))), TMovieSceneExternalValue<bool>());
		Channels.Add(TextChannel, FMovieSceneChannelMetaData("TextChannel", FText::FromString(TEXT("Test Text"))), TMovieSceneExternalValue<FString>());
	}

#if WITH_EDITOR
	virtual void AnalyzeWarnings(const UAnimGenOfflineGeneratorSection& Section, TArray<FAnimGenOfflineGenerationWarning>& OutWarnings) const override
	{
		Super::AnalyzeWarnings(Section, OutWarnings);
		if (!TestWarningChannelName.IsNone())
		{
			FAnimGenOfflineGenerationWarning& Warning = OutWarnings.AddDefaulted_GetRef();
			Warning.Code = FName("Test.ChannelWarning");
			Warning.Message = FText::FromString(TEXT("The test channel has a warning."));
			Warning.ChannelName = TestWarningChannelName;
		}
	}

	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override
	{
		Super::PostEditChangeProperty(PropertyChangedEvent);

		// Changing the mode resets the value, as a generator with dependent properties would.
		if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UAnimGenOfflineScriptingTestGenerator, TestMode))
		{
			TestValue = 0;
		}
	}
#endif

	// The axis the test model faces. Tests change it to check the facing math against another axis than X.
	FVector TestFacingAxis = FVector::ForwardVector;

	// Makes the generated animation turn, drift sideways, rise and rotate a bone, see UAnimGenOfflineScriptingTestEditor.
	bool bTestTurningMotion = false;

	// Makes the generated animation run straight along world X with the feet carried along, or planting in turn with bTestSteppingFeet.
	bool bTestStraightRunMotion = false;
	bool bTestSteppingFeet = false;

	// When set, the generator reports a warning that names this channel, as a generator with a limit on one channel would.
	FName TestWarningChannelName;

	// Lists a pose target channel beyond full body and the effectors, as a generator with a target kind of its own would.
	bool bTestExtraPoseTargetChannel = false;

	UPROPERTY(EditAnywhere, Category = "Test", meta = (PasswordField = true))
	FString TestSecret;

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UObject> TestObject;

	UPROPERTY(EditAnywhere, Category = "Test")
	TSoftObjectPtr<USkeletalMesh> TestSoftMesh;

	// Declared before its condition on purpose, so the import has to apply the condition first.
	UPROPERTY(EditAnywhere, Category = "Test", meta = (EditCondition = "bTestGate"))
	int32 TestGatedValue = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	bool bTestGate = false;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 TestMode = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 TestValue = 5;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 TestSeed = 7;

	UPROPERTY(EditAnywhere, Category = "Test")
	FAnimGenOfflineScriptingTestStruct TestStruct;

	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<TObjectPtr<UObject>> TestObjects;

	// Names in every place the import can meet one: a value, an array element, a map key and a struct member in a map.
	UPROPERTY(EditAnywhere, Category = "Test")
	FName TestName;

	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<FName> TestNames;

	UPROPERTY(EditAnywhere, Category = "Test")
	TMap<FName, int32> TestNameMap;

	UPROPERTY(EditAnywhere, Category = "Test")
	TMap<FName, FAnimGenOfflineScriptingTestStruct> TestStructMap;

	// Numbers of types a JSON number can be too large for, and a struct without references that has a text form.
	UPROPERTY(EditAnywhere, Category = "Test")
	float TestFloat = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Test")
	uint8 TestByte = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	FVector TestVector = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Test")
	FInstancedStruct TestInstancedStruct;

private:
	UPROPERTY()
	FMovieSceneAudioTriggerChannel LeftHandChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel RightHandChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel LeftFootChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel RightFootChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel HipsChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel ExtraPoseTargetChannel;

	UPROPERTY()
	FMovieSceneStringChannel TextChannel;
};

/** A test generator the Add Character dialog lists while a test registers it, so a favorite that names it is complete. Class pickers do not show it. */
UCLASS(HideDropdown, Transient, DisplayName = "Scripting Test Listed")
class UAnimGenOfflineScriptingListedGenerator : public UAnimGenOfflineScriptingTestGenerator
{
	GENERATED_BODY()
};

/** A test generator that works on the skeleton of an engine mesh no test character can play, so choosing it asks for another character mesh. */
UCLASS(Hidden, Transient, DisplayName = "Scripting Test Other Skeleton")
class UAnimGenOfflineScriptingOtherSkeletonGenerator : public UAnimGenOfflineScriptingTestGenerator
{
	GENERATED_BODY()

public:
	virtual FSoftObjectPath GetGenerationSkeletalMeshPath() const override
	{
		return FSoftObjectPath(TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	}
};

/** A trajectory generator whose settings pass every check and whose run fails, for the calls that are undone after their first write. */
UCLASS(Hidden, Transient)
class UAnimGenOfflineScriptingFailingTrajectoryGenerator : public UAnimGenOfflineTrajectoryGenerator
{
	GENERATED_BODY()

public:
	virtual bool GenerateTrajectorySpline(UMovieScene* MovieScene,
		UCineSplineComponent& SplineComponent,
		UAnimGenOfflineGeneratorSection& GeneratorSection,
		UMovieScene3DAttachSection& AttachSection) override
	{
		return false;
	}
};

/** The editor object of the scripting test generator. It maps three worker status codes to generation stages. */
UCLASS(Hidden, Transient)
class UAnimGenOfflineScriptingTestEditor : public UAnimGenOfflineMovementSourceTestEditor
{
	GENERATED_BODY()

public:
	static constexpr int32 DownloadingStatusCode = 1;
	static constexpr int32 LoadingModelStatusCode = 2;
	static constexpr int32 EncodingTextStatusCode = 3;

	// The turning motion per generated frame: the character yaws and drifts along world Y, the pelvis rises above the root
	// and one bone beside the pelvis yaws in the space of the root. Degrees and cm.
	static constexpr double TurnYawPerFrame = 3.0;
	static constexpr double TurnDriftPerFrame = 2.0;
	static constexpr double TurnPelvisRisePerFrame = 0.5;
	static constexpr double TurnBoneYawPerFrame = 2.0;

	// The straight run per generated frame in cm, and the frames a foot plants before it swings for as many frames at twice the speed.
	static constexpr double RunDistancePerFrame = 5.0;
	static constexpr int32 StepHalfCycleFrames = 6;

	// The bone that turns in the turning motion, which is a child of the root, and a child of it that swings around with it.
	static FName GetTurningBoneName()
	{
		return FName("ik_foot_root");
	}

	static FName GetTurningChildBoneName()
	{
		return FName("ik_foot_l");
	}

	static UAnimGenOfflinePoseGeneratorEditor* MakeInstance(UObject* Outer)
	{
		return NewObject<UAnimGenOfflineScriptingTestEditor>(Outer);
	}

	virtual int32 FinalizeFrameData(UAnimGenOfflineGeneratorSection& Section, const FReferenceSkeleton& RefSkeleton,
		const FAnimGenOfflineInferenceInput& Input, const FAnimGenOfflineInferenceOutput& Output,
		FAnimGenOfflineFrameData& OutFrameData) override
	{
		const int32 Result = Super::FinalizeFrameData(Section, RefSkeleton, Input, Output, OutFrameData);
		const UAnimGenOfflineScriptingTestGenerator* Generator = Cast<UAnimGenOfflineScriptingTestGenerator>(GetPoseGenerator());
		if (Result != 0 || !Generator)
		{
			return Result;
		}
		if (Generator->bTestStraightRunMotion)
		{
			MakeStraightRun(*Generator, RefSkeleton, OutFrameData);
			return Result;
		}
		if (!Generator->bTestTurningMotion)
		{
			return Result;
		}

		// The root track keeps the straight walk along its own X. The trajectory turns and shifts that walk in the world.
		const int32 NumFrames = OutFrameData.GetNumFrames();
		const int32 PelvisIndex = RefSkeleton.FindBoneIndex(Generator->GetEffectorBoneName(EAnimGenOfflineEffector::Hips));
		const int32 TurningBoneIndex = RefSkeleton.FindBoneIndex(GetTurningBoneName());
		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		TArray<FTransform> Trajectory;
		Trajectory.SetNum(NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			const double Frame = static_cast<double>(FrameIndex);
			Trajectory[FrameIndex] = FTransform(FRotator(0.0, TurnYawPerFrame * Frame, 0.0), FVector(0.0, TurnDriftPerFrame * Frame, 0.0));
			if (RefPose.IsValidIndex(PelvisIndex))
			{
				FTransform PelvisTransform = RefPose[PelvisIndex];
				PelvisTransform.AddToTranslation(FVector(0.0, 0.0, TurnPelvisRisePerFrame * Frame));
				OutFrameData.SetBoneTransform(FrameIndex, PelvisIndex, PelvisTransform);
			}
			if (RefPose.IsValidIndex(TurningBoneIndex))
			{
				FTransform TurningTransform = RefPose[TurningBoneIndex];
				const FQuat Turn(FVector::UpVector, FMath::DegreesToRadians(TurnBoneYawPerFrame * Frame));
				TurningTransform.SetRotation((Turn * TurningTransform.GetRotation()).GetNormalized());
				OutFrameData.SetBoneTransform(FrameIndex, TurningBoneIndex, TurningTransform);
			}
		}
		OutFrameData.SetTrajectoryTransforms(Trajectory);
		return Result;
	}

	// The root bone stays still and the trajectory runs along world X. Stepping feet hold their place for half a step cycle, then
	// swing ahead at twice the run speed, the right foot half a cycle after the left. Other feet move with the root.
	static void MakeStraightRun(const UAnimGenOfflineScriptingTestGenerator& Generator, const FReferenceSkeleton& RefSkeleton, FAnimGenOfflineFrameData& OutFrameData)
	{
		const int32 NumFrames = OutFrameData.GetNumFrames();
		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		if (RefPose.IsEmpty())
		{
			return;
		}
		TArray<FTransform> Trajectory;
		Trajectory.SetNum(NumFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
		{
			Trajectory[FrameIndex] = FTransform(FVector(RunDistancePerFrame * static_cast<double>(FrameIndex), 0.0, 0.0));
			OutFrameData.SetBoneTransform(FrameIndex, 0, RefPose[0]);
		}
		OutFrameData.SetTrajectoryTransforms(Trajectory);
		if (!Generator.bTestSteppingFeet)
		{
			return;
		}
		const FName FootBoneNames[] = {Generator.GetEffectorBoneName(EAnimGenOfflineEffector::LeftFoot), Generator.GetEffectorBoneName(EAnimGenOfflineEffector::RightFoot)};
		for (int32 FootIndex = 0; FootIndex < 2; ++FootIndex)
		{
			const int32 FootBoneIndex = RefSkeleton.FindBoneIndex(FootBoneNames[FootIndex]);
			if (!RefPose.IsValidIndex(FootBoneIndex) || FootBoneIndex == 0)
			{
				continue;
			}
			FTransform ParentToRoot = FTransform::Identity;
			for (int32 BoneIndex = RefSkeleton.GetParentIndex(FootBoneIndex); BoneIndex > 0; BoneIndex = RefSkeleton.GetParentIndex(BoneIndex))
			{
				ParentToRoot = ParentToRoot * RefPose[BoneIndex];
			}
			const FTransform FootToRoot = RefPose[FootBoneIndex] * ParentToRoot;
			double FootWorldX = 0.0;
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				const int32 CyclePosition = (FrameIndex + FootIndex * StepHalfCycleFrames) % (2 * StepHalfCycleFrames);
				if (FrameIndex > 0 && CyclePosition >= StepHalfCycleFrames)
				{
					FootWorldX += 2.0 * RunDistancePerFrame;
				}
				FTransform FootTransform = FootToRoot;
				FootTransform.AddToTranslation(FVector(FootWorldX - RunDistancePerFrame * static_cast<double>(FrameIndex), 0.0, 0.0));
				OutFrameData.SetBoneTransform(FrameIndex, FootBoneIndex, FootTransform.GetRelativeTransform(ParentToRoot));
			}
		}
	}

	// Reports one fact for the generation report, so the scripting tests see how the facts of a generator reach a script.
	virtual bool AddGenerationReportFacts(FJsonObject& OutFacts) const override
	{
		OutFacts.SetStringField(TEXT("test_fact"), TEXT("from_editor"));
		return true;
	}

	virtual UE::AnimGenOffline::EAnimGenOfflineGenerationStage GetGenerationStage(int32 StatusCode) const override
	{
		using namespace UE::AnimGenOffline;
		switch (StatusCode)
		{
		case DownloadingStatusCode:
			return EAnimGenOfflineGenerationStage::Downloading;
		case LoadingModelStatusCode:
			return EAnimGenOfflineGenerationStage::LoadingModel;
		case EncodingTextStatusCode:
			return EAnimGenOfflineGenerationStage::EncodingText;
		default:
			return Super::GetGenerationStage(StatusCode);
		}
	}
};

/** Runs a function when a pending script result completes, which is how a script continues after a generation. */
UCLASS(Hidden, Transient)
class UAnimGenOfflineScriptingTestListener : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void HandleCompleted(UAsyncFunctionResult* Result)
	{
		++NumCompletions;
		if (Callback)
		{
			Callback();
		}
	}

	TFunction<void()> Callback;
	int32 NumCompletions = 0;
};
