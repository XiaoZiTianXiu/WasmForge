// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineCircularTrajectoryGenerator.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineImportedTrajectoryGenerator.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineScriptingSubsystem.h"
#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflineStraightTrajectoryGenerator.h"
#include "AnimGenOfflineTrajectoryTurn.h"
#include "AnimGenOfflineTurnTrajectoryGenerator.h"
#include "AnimGenOfflineWaypointTrajectoryGenerator.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CineSplineComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneToolsModule.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tests/AutomationCommon.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::AnimGenOffline::Tests::TrajectoryTurn
{
	// Degrees a facing read back from keys or from the rail may be away from the formula.
	constexpr double YawTolerance = 0.05;

	// The distance in cm a character may move between two frames of a turn on the spot, which is none.
	constexpr double StandingTolerance = 1.0e-3;

	const FName FacingOffsetPropertyName(TEXT("FacingYawOffset"));
	const FName RailPositionPropertyName(TEXT("CurrentPositionOnRail"));

	bool IsYawNear(double ActualYaw, double ExpectedYaw, double Tolerance)
	{
		return FMath::Abs(FMath::FindDeltaAngleDegrees(ActualYaw, ExpectedYaw)) <= Tolerance;
	}

	// The build input of a section of the given duration for a model that faces along Y, at 30 frames per second.
	FTrajectoryBuildInput MakeBuildInput(double SectionDurationSeconds)
	{
		FTrajectoryBuildInput Input;
		Input.SectionDurationSeconds = SectionDurationSeconds;
		return Input;
	}

	// Saves a generator as an asset does, with the values that differ from its defaults, and loads that data into another one.
	bool SaveAndLoadGenerator(UObject& Source, UObject& Target)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes, true);
		FObjectAndNameAsStringProxyArchive Save(Writer, false);
		Source.Serialize(Save);
		FMemoryReader Reader(Bytes, true);
		FObjectAndNameAsStringProxyArchive Load(Reader, false);
		Target.Serialize(Load);
		return !Load.IsError();
	}

	// The yaw offset the test path of the generation test asks for at a time: turned back a quarter turn until half a second,
	// at the facing of the path from 1.5 to 4.5 seconds, and half a turn to the left from 6 seconds on.
	double GetTestPathOffset(double Time)
	{
		if (Time <= 0.5)
		{
			return -90.0;
		}
		if (Time <= 1.5)
		{
			return -90.0 + 90.0 * (Time - 0.5);
		}
		if (Time <= 4.5)
		{
			return 0.0;
		}
		if (Time <= 6.0)
		{
			return -180.0 * (Time - 4.5) / 1.5;
		}
		return -180.0;
	}

	// The distance in cm the test path of the generation test has covered at a time: it moves at 100 cm/s from 1.5 to 4.5 seconds.
	double GetTestPathDistance(double Time)
	{
		return 100.0 * FMath::Clamp(Time - 1.5, 0.0, 3.0);
	}

	// Reads facing offset keys through a channel on the frames of several display rates, section starts and tick resolutions and
	// reports the first frame at which the channel is not at the offset the keys give by their own linear interpolation.
	void VerifyKeysInChannel(FAutomationTestBase& Test, const TCHAR* What, const FTrajectoryFacingOffsetKeys& Keys, double Duration, double LargestRate)
	{
		const FFrameRate TickResolutions[] = {FFrameRate(24000, 1), FFrameRate(60000, 1), FFrameRate(705600, 1), FFrameRate(1000, 1)};
		const FFrameRate DisplayRates[] = {FFrameRate(24, 1), FFrameRate(30, 1), FFrameRate(60, 1), FFrameRate(30000, 1001)};
		const int32 StartSeconds[] = {0, 3, -2};
		FMovieSceneFloatChannel Channel;
		for (const FFrameRate& TickResolution : TickResolutions)
		{
			// A key sits on a whole tick, so the channel may be off by what the fastest turn covers in one tick.
			const double Tolerance = 1.0e-3 + LargestRate / TickResolution.AsDecimal();
			for (const int32 StartSecond : StartSeconds)
			{
				const FFrameNumber FirstTick = TickResolution.AsFrameNumber(static_cast<double>(StartSecond));
				Channel.Reset();
				for (int32 KeyIndex = 0; KeyIndex < Keys.TimesInSeconds.Num() && KeyIndex < Keys.YawOffsets.Num(); ++KeyIndex)
				{
					Channel.AddLinearKey(FirstTick + (Keys.TimesInSeconds[KeyIndex] * TickResolution).RoundToFrame(), Keys.YawOffsets[KeyIndex]);
				}
				for (const FFrameRate& DisplayRate : DisplayRates)
				{
					const int32 NumFrames = FMath::FloorToInt32(Duration * DisplayRate.AsDecimal());
					for (int32 FrameIndex = 0; FrameIndex <= NumFrames; ++FrameIndex)
					{
						const FFrameNumber FrameTick = FirstTick + FFrameRate::TransformTime(FFrameTime(FrameIndex), DisplayRate, TickResolution).RoundToFrame();
						const double Time = TickResolution.AsSeconds(FFrameTime(FrameTick - FirstTick));
						float Offset = 0.0f;
						Channel.Evaluate(FFrameTime(FrameTick), Offset);
						if (!FMath::IsNearlyEqual(static_cast<double>(Offset), Keys.Evaluate(Time), Tolerance))
						{
							Test.AddError(FString::Printf(
								TEXT("%s, frame %d at %.3f fps starting at %d s with %.0f ticks per second: the channel gives %.4f degrees, the keys %.4f"),
								What, FrameIndex, DisplayRate.AsDecimal(), StartSecond, TickResolution.AsDecimal(), Offset, Keys.Evaluate(Time)));
							return;
						}
					}
				}
			}
		}
	}

	// Builds an animation in memory on the skeleton of the mesh, with one root key per given position and rotation at 30 per second.
	UAnimSequence* MakeRootAnimation(USkeletalMesh& Mesh, TConstArrayView<FVector> RootPositions, TConstArrayView<FQuat> RootRotations)
	{
		UAnimSequence* Animation = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Animation->SetSkeleton(Mesh.GetSkeleton());
		TArray<FVector> Positions(RootPositions);
		TArray<FQuat> Rotations(RootRotations);
		TArray<FVector> Scales;
		Scales.Init(FVector::OneVector, Positions.Num());
		constexpr bool bShouldTransact = false;
		const FName RootBoneName = Mesh.GetRefSkeleton().GetBoneName(0);
		IAnimationDataController& Controller = Animation->GetController();
		Controller.OpenBracket(FText::FromString(TEXT("Building a trajectory turn test animation")), bShouldTransact);
		Controller.InitializeModel();
		Controller.UpdateWithSkeleton(Mesh.GetSkeleton(), bShouldTransact);
		Controller.SetFrameRate(FFrameRate(30, 1), bShouldTransact);
		Controller.SetNumberOfFrames(FMath::Max(Positions.Num() - 1, 1), bShouldTransact);
		Controller.AddBoneCurve(RootBoneName, bShouldTransact);
		Controller.SetBoneTrackKeys(RootBoneName, Positions, Rotations, Scales, bShouldTransact);
		Controller.NotifyPopulated();
		Controller.CloseBracket(bShouldTransact);
		Animation->RefreshCacheData();
		Animation->CacheDerivedDataForCurrentPlatform();
		Animation->WaitOnExistingCompression();
		return Animation;
	}

	TSharedPtr<FJsonObject> ParseJsonText(const FString& Text)
	{
		TSharedPtr<FJsonObject> Json;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		FJsonSerializer::Deserialize(Reader, Json);
		return Json;
	}

	// The keys of a float channel: ticks and values.
	struct FChannelKeys
	{
		TArray<FFrameNumber> Ticks;
		TArray<float> Values;

		bool operator==(const FChannelKeys& Other) const
		{
			return Ticks == Other.Ticks && Values == Other.Values;
		}
	};

	// A character with a spline in a sequence of its own, with automatic generation switched off while the test runs.
	struct FTurnSequenceState
	{
		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		TArray<TStrongObjectPtr<UAnimSequence>> Animations;
		bool bPreviousLiveUpdate = false;
		bool bLiveUpdateOverridden = false;
		bool bSuppressed = false;
		bool bRegistered = false;

		~FTurnSequenceState()
		{
			if (Sequence)
			{
				Sequence->Close();
			}
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Trajectory test teardown")));
			}
			if (bRegistered)
			{
				FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
				Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			}
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (bSuppressed && Manager)
			{
				Manager->PopAutoGenerateSuppression();
			}
			if (bLiveUpdateOverridden)
			{
				GetMutableDefault<UAnimGenOfflineEditorUserState>()->SetLiveUpdateEnabled(bPreviousLiveUpdate);
			}
		}

		bool Initialize(FAutomationTestBase& Test, const TCHAR* SequenceName)
		{
			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (!Test.TestNotNull(TEXT("Generation manager exists"), Manager) || !Manager)
			{
				return false;
			}
			Manager->PushAutoGenerateSuppression();
			bSuppressed = true;
			UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
			bPreviousLiveUpdate = UserState->IsLiveUpdateEnabled();
			bLiveUpdateOverridden = true;
			UserState->SetLiveUpdateEnabled(false);
			FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
			Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			bRegistered = true;
			Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(SequenceName);
			if (!Test.TestTrue(TEXT("Dedicated sequence is open"), Sequence->IsOpen()))
			{
				return false;
			}
			FAnimGenOfflineAddCharacterOptions Options;
			Options.PoseGeneratorClass = UAnimGenOfflineRegressionGenerator::StaticClass();
			Options.SkeletalMeshPath = GetDefault<UAnimGenOfflineRegressionGenerator>()->GetGenerationSkeletalMeshPath();
			Options.ControlRigAssetPath = GetDefault<UAnimGenOfflineRegressionGenerator>()->GetControlRigAssetPath();
			Options.bCreateSpline = true;
			Options.bAddTransformTrack = true;
			Options.bSetupLayeredControlRig = false;
			return Test.TestTrue(TEXT("Plugin character created"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation))
				&& Test.TestTrue(TEXT("Plugin character output is valid"), Creation.IsValid());
		}

		// The float track of the spline binding that keys the given property of the rail, or null when the rail has none.
		UMovieSceneFloatTrack* FindRailTrack(const FName& PropertyName) const
		{
			const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			return FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, Creation.SplineActorBinding, PropertyName);
		}

		// The channel of that track over the generator section, or null.
		const FMovieSceneFloatChannel* FindRailChannel(const FName& PropertyName) const
		{
			const UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			const UMovieSceneFloatTrack* RailTrack = FindRailTrack(PropertyName);
			if (!RailTrack || !Section || !Section->HasStartFrame())
			{
				return nullptr;
			}
			const UMovieSceneFloatSection* RailSection = Cast<UMovieSceneFloatSection>(
				FAnimGenOfflineHelpers::FindActiveSectionAtFrame(RailTrack, Section->GetInclusiveStartFrame()));
			return RailSection ? RailSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0) : nullptr;
		}

		FChannelKeys GetRailKeys(const FName& PropertyName) const
		{
			FChannelKeys Keys;
			const FMovieSceneFloatChannel* Channel = FindRailChannel(PropertyName);
			if (Channel)
			{
				const TArrayView<const FFrameNumber> Times = Channel->GetTimes();
				const TArrayView<const FMovieSceneFloatValue> Values = Channel->GetValues();
				Keys.Ticks.Append(Times.GetData(), Times.Num());
				Keys.Values.Reserve(Values.Num());
				for (const FMovieSceneFloatValue& Value : Values)
				{
					Keys.Values.Add(Value.Value);
				}
			}
			return Keys;
		}
	};
}

// 1. Check single turns against the rate, angle and duration limits and the standing time a turn adds.
// 2. Build a straight path with and without turns and verify the added time, unchanged distance and points, six facing offset keys and their values in a channel at several rates and tick resolutions.
// 3. Verify a full spin, refusals past the rate or angle limit and of turns that fill the section, and that CheckLimits agrees.
// 4. Verify a turn along the path by time is keyed over the move and by distance is in the points, and that the turns sit on top of every facing mode of Straight and Circular.
// 5. Build Turn In Place with defaults, holds, a duration and refusals, check the waypoint turn limits, and verify saved turns beyond the limit load as saved and are refused.
// 6. Verify imported spline points at one place merge and facing offsets follow a spin and a turn ahead of the rail. No cleanup, generators are transient.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryTurnKeysTest, "Animation.AnimGenOffline.Core.Trajectory.TurnKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryTurnKeysTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::TrajectoryTurn;

	FString Error;

	// One turn: both directions up to a full turn are fine, a turn without an angle needs no duration, a turn with an angle
	// needs one, and the rate limit and the angle limit hold a turn that is exactly at them and refuse one just above.
	TestTrue(TEXT("A quarter turn to the right in a second is a turn"), CheckTurn(90.0, 1.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestTrue(TEXT("A quarter turn to the left in a second is a turn"), CheckTurn(-90.0, 1.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestEqual(TEXT("The angle limit is one full turn"), MaxTrajectoryTurnAngle, 360.0);
	TestTrue(TEXT("A full turn to the right in three seconds is a turn"), CheckTurn(360.0, 3.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestTrue(TEXT("A full turn to the left in three seconds is a turn"), CheckTurn(-360.0, 3.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestTrue(TEXT("No angle needs no duration"), CheckTurn(0.0, 0.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestTrue(TEXT("A turn at the rate limit is a turn"), CheckTurn(MaxTrajectoryTurnRate, 1.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestTrue(TEXT("A short turn at the rate limit is a turn"), CheckTurn(MaxTrajectoryTurnRate * 0.1, 0.1, TEXT("Angle"), TEXT("Duration"), Error));
	TestFalse(TEXT("A turn just above the rate limit is refused"),
		CheckTurn(MaxTrajectoryTurnRate * 0.5 + 0.5, 0.5, TEXT("TurnAngleAtStart"), TEXT("TurnDurationAtStart"), Error));
	TestTrue(TEXT("The refusal names the settings and the limit"), Error.Contains(TEXT("TurnAngleAtStart")) && Error.Contains(TEXT("TurnDurationAtStart"))
		&& Error.Contains(TEXT("degrees per second")));
	TestFalse(TEXT("A turn to the left just above the rate limit is refused"), CheckTurn(-MaxTrajectoryTurnRate * 0.5 - 0.5, 0.5, TEXT("Angle"), TEXT("Duration"), Error));
	TestFalse(TEXT("A turn in no time is refused"), CheckTurn(90.0, 0.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestTrue(TEXT("The refusal of a duration of zero says so"), Error.Contains(TEXT("must be above zero")));
	TestFalse(TEXT("A turn in a negative time is refused"), CheckTurn(90.0, -1.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestFalse(TEXT("An angle beyond a full turn to the right is refused"), CheckTurn(361.0, 100.0, TEXT("TurnAngleAtEnd"), TEXT("TurnDurationAtEnd"), Error));
	TestTrue(TEXT("The refusal of an angle names the setting and the limit"), Error.Contains(TEXT("TurnAngleAtEnd"))
		&& Error.Contains(TEXT("between -360 and 360 degrees")));
	TestFalse(TEXT("An angle beyond a full turn to the left is refused"), CheckTurn(-361.0, 100.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestFalse(TEXT("An angle that is not a number is refused"), CheckTurn(FMath::Sqrt(-1.0), 1.0, TEXT("Angle"), TEXT("Duration"), Error));
	TestEqual(TEXT("A turn stands for its duration"), GetTurnStandingTime(90.0, 1.5), 1.5);
	TestEqual(TEXT("No turn stands for no time"), GetTurnStandingTime(0.0, 1.5), 0.0);

	// Straight: 300 cm at 100 cm/s. Without a turn there are no keys. The turns add their time to the standing time and
	// change neither the distance nor the speeds nor the spline points.
	FTrajectoryBuildOutput Plain;
	FTrajectoryBuildOutput Turned;
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(300.0);
		Generator->GetSpeedProfile().Speed = 100.0;
		Generator->GetSpeedProfile().HoldDurationAtStart = 0.5;
		Generator->GetSpeedProfile().HoldDurationAtEnd = 0.5;
		if (!TestTrue(TEXT("The path without a turn builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Plain, Error)))
		{
			return true;
		}
		TestTrue(TEXT("A path without a turn has no facing offset keys"), Plain.FacingOffsetKeys.TimesInSeconds.IsEmpty() && !Plain.FacingOffsetKeys.HasTurn());
		TestNearlyEqual(TEXT("The path without a turn takes 4 seconds"), Plain.DurationSeconds, 4.0, 1.0e-9);

		// A turn with its angle left at zero changes nothing, whatever its duration says.
		Generator->SetTurnAtStart(0.0, 7.0);
		Generator->SetTurnAtEnd(0.0, 9.0);
		if (TestTrue(TEXT("Turn durations without an angle build"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error)))
		{
			TestTrue(TEXT("Turn durations without an angle change nothing"), Turned.DurationSeconds == Plain.DurationSeconds && Turned.PathLength == Plain.PathLength
				&& Turned.FacingOffsetKeys.TimesInSeconds.IsEmpty() && Turned.SpeedProfile.GetDistanceAtTime(2.0) == Plain.SpeedProfile.GetDistanceAtTime(2.0));
		}

		Generator->SetTurnAtStart(90.0, 1.0);
		Generator->SetTurnAtEnd(-180.0, 1.5);
		if (TestTrue(TEXT("The path with two turns builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error)))
		{
			TestNearlyEqual(TEXT("The turns add their time to the section"), Turned.DurationSeconds, 6.5, 1.0e-9);
			TestNearlyEqual(TEXT("The turns leave the distance"), Turned.PathLength, 300.0, 1.0e-9);
			TestNearlyEqual(TEXT("The character stands until the turn at the start is over"), Turned.SpeedProfile.GetDistanceAtTime(1.5), 0.0, 1.0e-9);
			TestNearlyEqual(TEXT("The character moves at its speed after the turn"), Turned.SpeedProfile.GetDistanceAtTime(2.5), 100.0, 1.0e-9);
			TestNearlyEqual(TEXT("The character has arrived before the turn at the end"), Turned.SpeedProfile.GetDistanceAtTime(4.5), 300.0, 1.0e-9);
			bool bSamePoints = Turned.SplinePoints.Num() == Plain.SplinePoints.Num();
			for (int32 PointIndex = 0; PointIndex < Turned.SplinePoints.Num() && bSamePoints; ++PointIndex)
			{
				bSamePoints = Turned.SplinePoints[PointIndex].Equals(Plain.SplinePoints[PointIndex], 0.0);
			}
			TestTrue(TEXT("The turns leave the spline points"), bSamePoints);
			const double ExpectedTimes[] = {0.0, 0.5, 1.5, 4.5, 6.0, 6.5};
			const float ExpectedOffsets[] = {-90.0f, -90.0f, 0.0f, 0.0f, -180.0f, -180.0f};
			if (TestEqual(TEXT("A key at the start, at both ends of both turns and at the end"), Turned.FacingOffsetKeys.TimesInSeconds.Num(), 6)
				&& TestEqual(TEXT("One offset per key"), Turned.FacingOffsetKeys.YawOffsets.Num(), 6))
			{
				for (int32 KeyIndex = 0; KeyIndex < 6; ++KeyIndex)
				{
					TestNearlyEqual(TEXT("Facing offset key time"), Turned.FacingOffsetKeys.TimesInSeconds[KeyIndex], ExpectedTimes[KeyIndex], 1.0e-9);
					TestEqual(TEXT("Facing offset key value"), Turned.FacingOffsetKeys.YawOffsets[KeyIndex], ExpectedOffsets[KeyIndex]);
				}
			}
			const double ProbeTimes[] = {0.0, 0.25, 0.5, 1.0, 1.5, 3.0, 4.5, 5.25, 6.0, 6.5};
			for (const double ProbeTime : ProbeTimes)
			{
				TestNearlyEqual(TEXT("The keys give the offset of the two turns"), Turned.FacingOffsetKeys.Evaluate(ProbeTime), GetTestPathOffset(ProbeTime), 1.0e-6);
			}
			VerifyKeysInChannel(*this, TEXT("Two turns"), Turned.FacingOffsetKeys, 6.5, 120.0);
		}

		// A turn during a hold of zero length starts with the section, and a spin of a full turn is a full turn.
		Generator->GetSpeedProfile().HoldDurationAtStart = 0.0;
		Generator->SetTurnAtStart(360.0, 3.0);
		Generator->SetTurnAtEnd(0.0);
		if (TestTrue(TEXT("A spin without a hold builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error)))
		{
			TestNearlyEqual(TEXT("A spin without a hold starts turned back a full turn"), Turned.FacingOffsetKeys.Evaluate(0.0), -360.0, 1.0e-6);
			TestNearlyEqual(TEXT("A spin turns at one rate"), Turned.FacingOffsetKeys.Evaluate(1.0), -240.0, 1.0e-4);
			TestNearlyEqual(TEXT("A spin ends at the facing of the path"), Turned.FacingOffsetKeys.Evaluate(3.0), 0.0, 1.0e-6);
			TestEqual(TEXT("A spin without a hold has a key at its start, at its end, at the arrival and at the end of the section"),
				Turned.FacingOffsetKeys.TimesInSeconds.Num(), 4);
			VerifyKeysInChannel(*this, TEXT("A spin"), Turned.FacingOffsetKeys, Turned.DurationSeconds, 120.0);
		}

		// Refusals: a rate above the limit, an angle above the limit, and turns that leave no time to move in a section that
		// keeps its length.
		Generator->SetTurnAtStart(MaxTrajectoryTurnRate * 0.5 + 1.0, 0.5);
		TestFalse(TEXT("A turn at the start above the rate limit is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		TestTrue(TEXT("The refusal names TurnAngleAtStart"), Error.Contains(TEXT("TurnAngleAtStart")) && Error.Contains(TEXT("degrees per second"))
			&& Turned.SplinePoints.IsEmpty());
		TestFalse(TEXT("The limits refuse the same turn"), Generator->CheckLimits(5.0, Error));

		// The angle limit is one full turn to either side: exactly a full turn builds, a degree more is refused with the reason.
		Generator->SetTurnAtStart(360.0, 3.0);
		Generator->SetTurnAtEnd(-360.0, 3.0);
		TestTrue(TEXT("A full turn at the start and a full turn back at the end build"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		TestTrue(TEXT("The limits take a full turn at the start and a full turn back at the end"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurnAtStart(361.0, 3.0);
		Generator->SetTurnAtEnd(0.0);
		TestFalse(TEXT("A turn at the start beyond a full turn is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		TestTrue(TEXT("That refusal names TurnAngleAtStart and the angle limit"), Error.Contains(TEXT("TurnAngleAtStart"))
			&& Error.Contains(TEXT("between -360 and 360 degrees")) && Turned.SplinePoints.IsEmpty());
		TestFalse(TEXT("The limits refuse a turn at the start beyond a full turn"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurnAtStart(0.0);
		Generator->SetTurnAtEnd(-361.0, 3.0);
		TestFalse(TEXT("A turn at the end beyond a full turn to the left is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		TestTrue(TEXT("That refusal names TurnAngleAtEnd and the angle limit"), Error.Contains(TEXT("TurnAngleAtEnd"))
			&& Error.Contains(TEXT("between -360 and 360 degrees")));
		TestFalse(TEXT("The limits refuse a turn at the end beyond a full turn to the left"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurnAtEnd(0.0);
		Generator->SetTurnAtStart(90.0, 0.0);
		TestFalse(TEXT("A turn with a duration of zero is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::SectionLength);
		Generator->SetTurnAtStart(90.0, 3.0);
		Generator->SetTurnAtEnd(90.0, 3.0);
		TestFalse(TEXT("Turns that take the whole section are refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		TestTrue(TEXT("That refusal gives a reason"), !Error.IsEmpty());
	}

	// The turn along the path by time: the spline points keep one facing and the keys carry the turn over the time the
	// character moves. By distance, which is the default, the points carry it and there are no keys.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(400.0);
		Generator->GetSpeedProfile().Speed = 100.0;
		Generator->GetSpeedProfile().HoldDurationAtStart = 1.0;
		Generator->SetTurnAlongPath(true, 180.0);
		if (TestTrue(TEXT("A turn by distance builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Plain, Error)))
		{
			TestTrue(TEXT("A turn by distance is in the spline points"), Plain.SplinePoints.Num() == 3 && Plain.FacingOffsetKeys.TimesInSeconds.IsEmpty()
				&& IsYawNear(Plain.SplinePoints.Last().Rotator().Yaw - Plain.SplinePoints[0].Rotator().Yaw, 180.0, 1.0e-6));
		}
		Generator->SetTurnBasis(EAnimGenOfflineTrajectoryTurnBasis::Time);
		if (TestTrue(TEXT("A turn by time builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error)))
		{
			TestTrue(TEXT("A turn by time leaves the spline points one facing"), Turned.SplinePoints.Num() == 2
				&& IsYawNear(Turned.SplinePoints.Last().Rotator().Yaw, Turned.SplinePoints[0].Rotator().Yaw, 1.0e-9));
			TestNearlyEqual(TEXT("A turn by time waits for the hold"), Turned.FacingOffsetKeys.Evaluate(1.0), 0.0, 1.0e-6);
			TestNearlyEqual(TEXT("A turn by time is halfway at half the time the character moves"), Turned.FacingOffsetKeys.Evaluate(3.0), 90.0, 1.0e-4);
			TestNearlyEqual(TEXT("A turn by time is done on arrival"), Turned.FacingOffsetKeys.Evaluate(5.0), 180.0, 1.0e-6);
		}
		Generator->SetDistance(10.0);
		TestFalse(TEXT("A turn by time that is faster than the rate limit is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		TestTrue(TEXT("That refusal names the turn basis"), Error.Contains(TEXT("TurnBasis")));
	}

	// The offset sits on top of every facing mode: the turns leave the spline points of each mode as they are and add the same
	// keys, so the facing is the one of the mode plus the offset. Straight has three modes, Circular five.
	{
		const EAnimGenOfflineTrajectoryFacing FacingModes[] = {EAnimGenOfflineTrajectoryFacing::AlongPath, EAnimGenOfflineTrajectoryFacing::Character,
			EAnimGenOfflineTrajectoryFacing::World, EAnimGenOfflineTrajectoryFacing::TowardCenter, EAnimGenOfflineTrajectoryFacing::AwayFromCenter};
		for (int32 ShapeIndex = 0; ShapeIndex < 2; ++ShapeIndex)
		{
			for (const EAnimGenOfflineTrajectoryFacing FacingMode : FacingModes)
			{
				const bool bFacesCenter = FacingMode == EAnimGenOfflineTrajectoryFacing::TowardCenter || FacingMode == EAnimGenOfflineTrajectoryFacing::AwayFromCenter;
				if (ShapeIndex == 0 && bFacesCenter)
				{
					continue;
				}
				UAnimGenOfflineProceduralTrajectoryGenerator* Generator = ShapeIndex == 0
					? static_cast<UAnimGenOfflineProceduralTrajectoryGenerator*>(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>())
					: static_cast<UAnimGenOfflineProceduralTrajectoryGenerator*>(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
				const TStrongObjectPtr<UAnimGenOfflineProceduralTrajectoryGenerator> GeneratorKeeper(Generator);
				if (!TestNotNull(TEXT("Generator exists"), Generator) || !Generator)
				{
					continue;
				}
				// The distance is given, so the path has the same points with and without the standing time of the turns.
				Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
				Generator->SetSnapToFrames(false);
				Generator->SetFacing(FacingMode, 30.0);
				const bool bPlainBuilt = Generator->BuildTrajectory(MakeBuildInput(5.0), Plain, Error);
				Generator->SetTurnAtStart(-45.0, 0.5);
				Generator->SetTurnAtEnd(300.0, 1.0);
				const bool bTurnedBuilt = Generator->BuildTrajectory(MakeBuildInput(5.0), Turned, Error);
				bool bIsOnTop = bPlainBuilt && bTurnedBuilt && Plain.SplinePoints.Num() == Turned.SplinePoints.Num() && Turned.FacingOffsetKeys.TimesInSeconds.Num() == 4
					&& FMath::IsNearlyEqual(Turned.DurationSeconds, Plain.DurationSeconds + 1.5, 1.0e-9)
					&& FMath::IsNearlyEqual(Turned.FacingOffsetKeys.Evaluate(0.0), 45.0, 1.0e-6) && FMath::IsNearlyEqual(Turned.FacingOffsetKeys.Evaluate(0.5), 0.0, 1.0e-6)
					&& FMath::IsNearlyEqual(Turned.FacingOffsetKeys.Evaluate(Turned.DurationSeconds - 1.0), 0.0, 1.0e-6)
					&& FMath::IsNearlyEqual(Turned.FacingOffsetKeys.Evaluate(Turned.DurationSeconds), 300.0, 1.0e-6);
				for (int32 PointIndex = 0; PointIndex < Turned.SplinePoints.Num() && bIsOnTop; ++PointIndex)
				{
					bIsOnTop = IsYawNear(Turned.SplinePoints[PointIndex].Rotator().Yaw, Plain.SplinePoints[PointIndex].Rotator().Yaw, 1.0e-9);
				}
				TestTrue(FString::Printf(TEXT("Shape %d, facing mode %d: the turns sit on top of the facing of the mode"), ShapeIndex, static_cast<int32>(FacingMode)), bIsOnTop);
			}
		}
	}

	// Turn In Place: with the defaults a quarter turn to the right over the section. Holds, a duration, snapping, refusals.
	{
		const TStrongObjectPtr<UAnimGenOfflineTurnTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineTurnTrajectoryGenerator>());
		FTrajectoryTurnOutput Turn;
		if (TestTrue(TEXT("The default turn in place builds"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error)))
		{
			TestTrue(TEXT("The default turn in place keeps the section"), !Turn.bResizesSection && Turn.DurationSeconds == 5.0);
			TestTrue(TEXT("The default turn in place is a quarter turn over the section"), Turn.FacingOffsetKeys.TimesInSeconds.Num() == 2
				&& FMath::IsNearlyEqual(Turn.FacingOffsetKeys.Evaluate(2.5), 45.0, 1.0e-6) && FMath::IsNearlyEqual(Turn.FacingOffsetKeys.Evaluate(5.0), 90.0, 1.0e-6));
		}
		Generator->SetTurnAngle(-360.0);
		Generator->SetMode(EAnimGenOfflineTurnTiming::Duration);
		Generator->SetDuration(3.02);
		Generator->SetHoldDurations(0.5, 0.5);
		if (TestTrue(TEXT("A turn in place with holds and a duration builds"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error)))
		{
			TestTrue(TEXT("A turn in place with a duration resizes the section to whole frames"), Turn.bResizesSection && FMath::IsNearlyEqual(Turn.DurationSeconds, 91.0 / 30.0, 1.0e-9));
			TestNearlyEqual(TEXT("The character stands through the hold at the start"), Turn.FacingOffsetKeys.Evaluate(0.5), 0.0, 1.0e-6);
			TestNearlyEqual(TEXT("The turn runs at one rate between the holds"), Turn.FacingOffsetKeys.Evaluate(1.51), -180.0, 1.0e-3);
			TestNearlyEqual(TEXT("The turn is over before the hold at the end"), Turn.FacingOffsetKeys.Evaluate(2.52), -360.0, 1.0e-6);
			VerifyKeysInChannel(*this, TEXT("A turn in place"), Turn.FacingOffsetKeys, Turn.DurationSeconds, 180.0);
		}
		Generator->SetTurnAngle(0.0);
		TestTrue(TEXT("A turn in place of no angle builds and does not turn"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error) && !Turn.FacingOffsetKeys.HasTurn());
		Generator->SetTurnAngle(90.0);
		Generator->SetHoldDurations(2.0, 2.0);
		TestFalse(TEXT("Holds that leave no time to turn are refused"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error));
		TestTrue(TEXT("That refusal says there is no time to turn"), Error.Contains(TEXT("no time to turn")));
		Generator->SetHoldDurations(0.0, 0.0);
		Generator->SetTurnAngle(360.0);
		Generator->SetDuration(0.5);
		TestFalse(TEXT("A turn in place above the rate limit is refused"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error));
		TestTrue(TEXT("That refusal names TurnAngle and the rate limit"), Error.Contains(TEXT("TurnAngle")) && Error.Contains(TEXT("degrees per second")));
		TestFalse(TEXT("The limits refuse the same turn in place"), Generator->CheckLimits(5.0, Error));

		// The angle limit is one full turn to either side: exactly a full turn builds, a degree more is refused with the reason.
		Generator->SetDuration(3.0);
		TestTrue(TEXT("A turn in place of a full turn to the right builds"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error)
			&& FMath::IsNearlyEqual(Turn.FacingOffsetKeys.Evaluate(3.0), 360.0, 1.0e-6));
		TestTrue(TEXT("The limits take a turn in place of a full turn to the right"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurnAngle(-360.0);
		TestTrue(TEXT("A turn in place of a full turn to the left builds"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error)
			&& FMath::IsNearlyEqual(Turn.FacingOffsetKeys.Evaluate(3.0), -360.0, 1.0e-6));
		TestTrue(TEXT("The limits take a turn in place of a full turn to the left"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurnAngle(361.0);
		TestFalse(TEXT("A turn in place beyond a full turn to the right is refused"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error));
		TestTrue(TEXT("That refusal names TurnAngle and the angle limit"), Error.Contains(TEXT("TurnAngle")) && Error.Contains(TEXT("between -360 and 360 degrees")));
		TestFalse(TEXT("The limits refuse a turn in place beyond a full turn to the right"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurnAngle(-361.0);
		TestFalse(TEXT("A turn in place beyond a full turn to the left is refused"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error));
		TestFalse(TEXT("The limits refuse a turn in place beyond a full turn to the left"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurnAngle(90.0);
		Generator->SetFacingAngle(400.0);
		TestFalse(TEXT("A facing angle beyond a full turn is refused"), Generator->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error));
		TestTrue(TEXT("Turn In Place is in the class picker and the waypoint generator is not"),
			!UAnimGenOfflineTurnTrajectoryGenerator::StaticClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_HideDropDown)
			&& UAnimGenOfflineWaypointTrajectoryGenerator::StaticClass()->HasAnyClassFlags(CLASS_HideDropDown));
	}

	// Waypoint: the limits of a waypoint path hold the same angle limit, one full turn to either side at each end.
	{
		const TStrongObjectPtr<UAnimGenOfflineWaypointTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineWaypointTrajectoryGenerator>());
		const TArray<FVector> Waypoints = {FVector(0.0, 0.0, 0.0), FVector(300.0, 0.0, 0.0)};
		Generator->SetWaypoints(Waypoints, false);
		Generator->SetSpeed(100.0);
		Generator->SetTurns(360.0, 2.0, -360.0, 2.0);
		TestTrue(TEXT("The limits take a waypoint path with a full turn at both ends"), Generator->CheckLimits(5.0, Error));
		Generator->SetTurns(361.0, 2.0, 0.0, 1.0);
		TestFalse(TEXT("The limits refuse a waypoint path that starts with a turn beyond a full turn"), Generator->CheckLimits(5.0, Error));
		TestTrue(TEXT("That refusal names TurnAngleAtStart and the angle limit"), Error.Contains(TEXT("TurnAngleAtStart"))
			&& Error.Contains(TEXT("between -360 and 360 degrees")));
		Generator->SetTurns(0.0, 1.0, -361.0, 2.0);
		TestFalse(TEXT("The limits refuse a waypoint path that ends with a turn beyond a full turn to the left"), Generator->CheckLimits(5.0, Error));
		TestTrue(TEXT("That refusal names TurnAngleAtEnd and the angle limit"), Error.Contains(TEXT("TurnAngleAtEnd"))
			&& Error.Contains(TEXT("between -360 and 360 degrees")));
	}

	// Saved data: a turn angle saved above the limit loads as it was saved and is not brought into range. The build and the
	// limits refuse it with the reason until the angle is set to a turn within the limit.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Saved(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Loaded(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Saved->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Saved->SetDistance(300.0);
		Saved->GetSpeedProfile().Speed = 100.0;
		Saved->SetTurnAtStart(720.0, 3.0);
		Saved->SetTurnAtEnd(-3000.0, 10.0);
		if (TestTrue(TEXT("A path saved with turns beyond a full turn loads"), SaveAndLoadGenerator(*Saved, *Loaded)))
		{
			TestTrue(TEXT("Loading keeps the saved turns"), Loaded->GetTurnAngleAtStart() == 720.0 && Loaded->GetTurnDurationAtStart() == 3.0
				&& Loaded->GetTurnAngleAtEnd() == -3000.0 && Loaded->GetTurnDurationAtEnd() == 10.0);
			TestFalse(TEXT("The build refuses the loaded turn at the start"), Loaded->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
			TestTrue(TEXT("That refusal names the loaded TurnAngleAtStart and the angle limit"), Error.Contains(TEXT("TurnAngleAtStart"))
				&& Error.Contains(TEXT("between -360 and 360 degrees")));
			TestFalse(TEXT("The limits refuse the loaded turn at the start"), Loaded->CheckLimits(5.0, Error));
			Loaded->SetTurnAtStart(360.0, 3.0);
			TestFalse(TEXT("The build refuses the loaded turn at the end"), Loaded->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
			TestTrue(TEXT("That refusal names the loaded TurnAngleAtEnd and the angle limit"), Error.Contains(TEXT("TurnAngleAtEnd"))
				&& Error.Contains(TEXT("between -360 and 360 degrees")));
			Loaded->SetTurnAtEnd(-360.0, 10.0);
			TestTrue(TEXT("The loaded path builds once its turns are within a full turn"), Loaded->BuildTrajectory(MakeBuildInput(5.0), Turned, Error));
		}

		const TStrongObjectPtr<UAnimGenOfflineTurnTrajectoryGenerator> SavedTurn(NewObject<UAnimGenOfflineTurnTrajectoryGenerator>());
		const TStrongObjectPtr<UAnimGenOfflineTurnTrajectoryGenerator> LoadedTurn(NewObject<UAnimGenOfflineTurnTrajectoryGenerator>());
		SavedTurn->SetTurnAngle(720.0);
		if (TestTrue(TEXT("A turn in place saved beyond a full turn loads"), SaveAndLoadGenerator(*SavedTurn, *LoadedTurn)))
		{
			FTrajectoryTurnOutput Turn;
			TestEqual(TEXT("Loading keeps the saved angle of a turn in place"), LoadedTurn->GetTurnAngle(), 720.0);
			TestFalse(TEXT("The build refuses the loaded turn in place"), LoadedTurn->BuildTurn(5.0, FFrameRate(30, 1), Turn, Error));
			TestTrue(TEXT("That refusal names the loaded TurnAngle and the angle limit"), Error.Contains(TEXT("TurnAngle"))
				&& Error.Contains(TEXT("between -360 and 360 degrees")));
			TestFalse(TEXT("The limits refuse the loaded turn in place"), LoadedTurn->CheckLimits(5.0, Error));
		}
	}

	// Imported: kept root samples at one place become one spline point, tied to the first sample of the run or to the last
	// sample of all when the run ends the path. Points at different places stay as they are.
	{
		const FTransform PlaceA(FQuat(FVector::UpVector, 0.0), FVector(0.0, 0.0, 0.0));
		const FTransform PlaceATurned(FQuat(FVector::UpVector, 1.0), FVector(0.0, 0.0, 0.0));
		const FTransform PlaceB(FQuat(FVector::UpVector, 1.0), FVector(0.0, 100.0, 0.0));
		const FTransform PlaceBTurned(FQuat(FVector::UpVector, 2.0), FVector(0.0, 100.0, 0.0));
		const FTransform PlaceC(FQuat(FVector::UpVector, 2.0), FVector(50.0, 100.0, 0.0));

		TArray<FTransform> Points = {PlaceA, PlaceATurned, PlaceB, PlaceBTurned, PlaceC};
		TArray<int32> Indices = {0, 10, 20, 30, 40};
		UAnimGenOfflineImportedTrajectoryGenerator::MergeSplinePointsAtOnePlace(Points, Indices, 41);
		TestTrue(TEXT("Runs at the start and in the middle keep their first sample"), Points.Num() == 3 && Indices == TArray<int32>({0, 20, 40})
			&& Points[0].GetRotation().Equals(PlaceA.GetRotation(), 1.0e-9) && Points[1].GetRotation().Equals(PlaceB.GetRotation(), 1.0e-9));

		Points = {PlaceA, PlaceB, PlaceBTurned};
		Indices = {0, 20, 40};
		UAnimGenOfflineImportedTrajectoryGenerator::MergeSplinePointsAtOnePlace(Points, Indices, 41);
		TestTrue(TEXT("A run that ends the path is tied to the last sample"), Points.Num() == 2 && Indices == TArray<int32>({0, 40})
			&& Points[1].GetRotation().Equals(PlaceB.GetRotation(), 1.0e-9));

		Points = {PlaceA, PlaceATurned, PlaceATurned};
		Indices = {0, 15, 30};
		UAnimGenOfflineImportedTrajectoryGenerator::MergeSplinePointsAtOnePlace(Points, Indices, 31);
		TestTrue(TEXT("A root that never leaves its place keeps two points"), Points.Num() == 2 && Indices == TArray<int32>({0, 30})
			&& Points[1].GetRotation().Equals(PlaceA.GetRotation(), 1.0e-9));

		Points = {PlaceA, PlaceB, PlaceC};
		Indices = {0, 20, 40};
		UAnimGenOfflineImportedTrajectoryGenerator::MergeSplinePointsAtOnePlace(Points, Indices, 41);
		TestTrue(TEXT("Points at different places stay as they are"), Points.Num() == 3 && Indices == TArray<int32>({0, 20, 40}));
	}

	// Imported: the yaw the rail has to add. Within the tolerance there is none. A root that turns while the rail holds one
	// rotation gets the turn, and a spin is followed around past half a turn.
	{
		TArray<double> SampleYaws;
		TArray<double> RailYaws;
		TArray<double> Offsets;
		SampleYaws.Init(0.0, 31);
		RailYaws.Init(0.0, 31);
		for (int32 SampleIndex = 0; SampleIndex < 31; ++SampleIndex)
		{
			SampleYaws[SampleIndex] = 0.15 * FMath::Sin(static_cast<double>(SampleIndex));
		}
		UAnimGenOfflineImportedTrajectoryGenerator::CalcFacingOffsets(SampleYaws, RailYaws, 0.1, Offsets);
		TestTrue(TEXT("A root within twice the tolerance of the rail needs no offset"), Offsets.IsEmpty());

		for (int32 SampleIndex = 0; SampleIndex < 31; ++SampleIndex)
		{
			SampleYaws[SampleIndex] = FRotator::NormalizeAxis(24.0 * static_cast<double>(SampleIndex));
		}
		UAnimGenOfflineImportedTrajectoryGenerator::CalcFacingOffsets(SampleYaws, RailYaws, 0.1, Offsets);
		if (TestEqual(TEXT("A spin gets an offset per sample"), Offsets.Num(), 31))
		{
			TestNearlyEqual(TEXT("A spin is followed past half a turn"), Offsets[10], 240.0, 1.0e-9);
			TestNearlyEqual(TEXT("A spin of two turns ends two turns on"), Offsets[30], 720.0, 1.0e-9);
			FTrajectoryFacingOffsetKeys Keys;
			ReduceFacingOffsetSamples(Offsets, 1.0 / 30.0, 0.1, Keys);
			TestEqual(TEXT("A spin at one rate needs two keys"), Keys.TimesInSeconds.Num(), 2);
			TestNearlyEqual(TEXT("The keys of a spin give the offset of every sample"), Keys.Evaluate(0.5), 360.0, 0.1);
		}

		// The rail turns with the path and the root turns ahead of it by a quarter turn for a while.
		for (int32 SampleIndex = 0; SampleIndex < 31; ++SampleIndex)
		{
			RailYaws[SampleIndex] = 3.0 * static_cast<double>(SampleIndex);
			SampleYaws[SampleIndex] = RailYaws[SampleIndex] + (SampleIndex >= 10 && SampleIndex <= 20 ? 90.0 : 0.0);
		}
		UAnimGenOfflineImportedTrajectoryGenerator::CalcFacingOffsets(SampleYaws, RailYaws, 0.1, Offsets);
		TestTrue(TEXT("The offset is the yaw of the root less the yaw of the rail"), Offsets.Num() == 31 && Offsets[5] == 0.0 && Offsets[15] == 90.0 && Offsets[25] == 0.0);
	}
	return true;
}

// 1. Create a plugin character in its own sequence and verify the rail facing offset turns the mount about the up axis only, with and without point rotation.
// 2. Generate a straight path without a turn and verify there is no offset track, then with a turn at both ends and verify range, offset track, six linear keys and the sampled character on three model rates.
// 3. Verify GetCharacterPath reports the turn, undo removes and redo restores the turn, and SetSectionRange moves the turn keys.
// 4. Delete the offset track and verify the path still samples, then regenerate with a start turn and without a turn and verify track and rail offset are removed.
// 5. Generate a circle that faces its center with a turn at its end, refuse a too fast turn by script, and verify property JSON clamps turn angles to a full turn.
// 6. Remove the character and verify no offset track is left. Cleanup closes the sequence, resets the undo history, unregisters the test generator and restores suppression and live update.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryTurnGenerateTest, "Animation.AnimGenOffline.Core.Trajectory.TurnGenerate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryTurnGenerateTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::TrajectoryTurn;

	const TSharedRef<FTurnSequenceState> State = MakeShared<FTurnSequenceState>();
	if (!State->Initialize(*this, TEXT("LS_TrajectoryTurn")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			AAnimGenOfflineSplineActor* Rail = State->Creation.SplineActor.Get();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			UAnimGenOfflineScriptingSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
			UMovieScene* MovieScene = Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
			if (!TestNotNull(TEXT("Generator section exists"), Section) || !Section || !TestNotNull(TEXT("Rail exists"), Rail) || !Rail
				|| !TestNotNull(TEXT("Movie scene exists"), MovieScene) || !MovieScene || !TestTrue(TEXT("Sequencer exists"), Sequencer.IsValid())
				|| !TestNotNull(TEXT("Scripting subsystem exists"), Subsystem) || !Subsystem || !GEditor)
			{
				return true;
			}
			const UCineSplineComponent* Spline = Rail->GetSplineComponent();
			const USceneComponent* Mount = Rail->GetDefaultAttachComponent();
			AActor* RailActor = Rail;
			if (!TestNotNull(TEXT("Spline exists"), Spline) || !Spline || !TestNotNull(TEXT("Rail mount exists"), Mount) || !Mount)
			{
				return true;
			}
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameNumber StartTick = TickResolution.AsFrameNumber(0.5);
			Section->SetRange(TRange<FFrameNumber>(StartTick, StartTick + TickResolution.AsFrameNumber(4.0)));
			FText GenerateError;

			// The rail alone: with no offset the mount is where the engine rail puts it, tick after tick. An offset turns the
			// mount about the up axis and moves nothing, and taking it away gives the first transform back exactly.
			Rail->CurrentPositionOnRail = 0.25f;
			RailActor->Tick(0.0f);
			const FTransform MountWithoutOffset = Mount->GetComponentTransform();
			RailActor->Tick(0.0f);
			TestTrue(TEXT("A rail without an offset places its mount the same way every tick"), Mount->GetComponentTransform().Equals(MountWithoutOffset, 0.0));
			const bool bUsedPointRotation = Rail->bUsePointRotation;
			const double OffsetsToTry[] = {37.0, -120.0, 540.0};
			for (int32 FlagIndex = 0; FlagIndex < 2; ++FlagIndex)
			{
				// The second pass is a rail as the spline drawing tool sets it up, which takes its rotation from the spline itself.
				Rail->bUsePointRotation = FlagIndex == 0 ? bUsedPointRotation : false;
				Rail->FacingYawOffset = 0.0f;
				RailActor->Tick(0.0f);
				const FTransform MountBefore = Mount->GetComponentTransform();
				for (const double OffsetToTry : OffsetsToTry)
				{
					Rail->FacingYawOffset = static_cast<float>(OffsetToTry);
					RailActor->Tick(0.0f);
					const FRotator TurnedRotation = Mount->GetComponentRotation();
					TestTrue(TEXT("The offset turns the mount about the up axis by its degrees"), IsYawNear(TurnedRotation.Yaw, MountBefore.Rotator().Yaw + OffsetToTry, 1.0e-3)
						&& FMath::IsNearlyEqual(TurnedRotation.Pitch, MountBefore.Rotator().Pitch, 1.0e-3) && FMath::IsNearlyEqual(TurnedRotation.Roll, MountBefore.Rotator().Roll, 1.0e-3));
					TestTrue(TEXT("The offset does not move the mount"), Mount->GetComponentLocation().Equals(MountBefore.GetLocation(), 1.0e-6));
				}
				Rail->FacingYawOffset = 0.0f;
				RailActor->Tick(0.0f);
				TestTrue(TEXT("Without the offset the mount is back where the engine rail puts it, bit for bit"), Mount->GetComponentTransform().Equals(MountBefore, 0.0));
			}
			Rail->bUsePointRotation = bUsedPointRotation;

			// A path without a turn: no offset track, no offset on the rail, and the rail keys of the plain path.
			UAnimGenOfflineStraightTrajectoryGenerator* Straight = NewObject<UAnimGenOfflineStraightTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
			Straight->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
			Straight->SetDistance(300.0);
			Straight->GetSpeedProfile().Speed = 100.0;
			Section->SetTrajectoryGenerator(Straight, false);
			if (!TestTrue(TEXT("The path without a turn generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				AddError(GenerateError.ToString());
				return true;
			}
			const FChannelKeys PlainRailKeys = State->GetRailKeys(RailPositionPropertyName);
			const TRange<FFrameNumber> PlainRange = Section->GetRange();
			TestNull(TEXT("A path without a turn has no facing offset track"), State->FindRailTrack(FacingOffsetPropertyName));
			TestEqual(TEXT("A path without a turn leaves the rail without an offset"), Rail->FacingYawOffset, 0.0f);
			TestTrue(TEXT("A path without a turn has its two rail keys"), PlainRailKeys.Ticks.Num() == 2 && PlainRailKeys.Values[0] == 0.0f && PlainRailKeys.Values[1] == 1.0f);

			// The path with a hold, a turn to the right, the walk, a half turn to the left and a hold: 6.5 seconds.
			Straight->GetSpeedProfile().HoldDurationAtStart = 0.5;
			Straight->GetSpeedProfile().HoldDurationAtEnd = 0.5;
			Straight->SetTurnAtStart(90.0, 1.0);
			Straight->SetTurnAtEnd(-180.0, 1.5);
			if (!TestTrue(TEXT("The path with two turns generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				AddError(GenerateError.ToString());
				return true;
			}
			const TRange<FFrameNumber> TurnedRange = FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, 6.5);
			const FChannelKeys TurnKeys = State->GetRailKeys(FacingOffsetPropertyName);
			const UMovieSceneFloatTrack* OffsetTrack = State->FindRailTrack(FacingOffsetPropertyName);
			TestTrue(TEXT("The turns make the section 6.5 seconds long"), Section->GetRange() == TurnedRange);
			if (!TestNotNull(TEXT("A path with turns has a facing offset track on the spline binding"), OffsetTrack) || !OffsetTrack
				|| !TestEqual(TEXT("The facing offset track has one section"), OffsetTrack->GetAllSections().Num(), 1)
				|| !TestEqual(TEXT("The turns have six keys"), TurnKeys.Ticks.Num(), 6))
			{
				return true;
			}
			TestTrue(TEXT("The facing offset section has the range of the generator section"), OffsetTrack->GetAllSections()[0] && OffsetTrack->GetAllSections()[0]->GetRange() == TurnedRange);
			TestTrue(TEXT("The facing offset keys span the section"), TurnKeys.Ticks[0] == TurnedRange.GetLowerBoundValue() && TurnKeys.Ticks.Last() == TurnedRange.GetUpperBoundValue());
			const FMovieSceneFloatChannel* OffsetChannel = State->FindRailChannel(FacingOffsetPropertyName);
			bool bAreKeysLinear = OffsetChannel != nullptr;
			if (OffsetChannel)
			{
				for (const FMovieSceneFloatValue& KeyValue : OffsetChannel->GetValues())
				{
					bAreKeysLinear &= KeyValue.InterpMode == RCIM_Linear;
				}
			}
			TestTrue(TEXT("The facing offset keys are linear"), bAreKeysLinear);

			// What a generation reads: the character sampled on the frames of the model. On three model rates the character is
			// where the speed puts it and has the yaw of the turns, and it does not move while it turns.
			const FFrameRate ModelRates[] = {FFrameRate(24, 1), FFrameRate(30, 1), FFrameRate(60, 1)};
			TArray<FTransform> SampledTransforms;
			for (const FFrameRate& ModelRate : ModelRates)
			{
				const int32 NumExpectedFrames = FMath::CeilToInt32(6.5 * ModelRate.AsDecimal());
				if (!TestTrue(TEXT("The character is sampled along the path with turns"), FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, SampledTransforms, ModelRate))
					|| !TestEqual(TEXT("One sample per model frame"), SampledTransforms.Num(), NumExpectedFrames))
				{
					continue;
				}
				const FVector FirstLocation = SampledTransforms[0].GetLocation();
				const double FirstYaw = SampledTransforms[0].Rotator().Yaw;
				for (int32 FrameIndex = 1; FrameIndex < SampledTransforms.Num(); ++FrameIndex)
				{
					const double Time = static_cast<double>(FrameIndex) / ModelRate.AsDecimal();
					const double PreviousTime = static_cast<double>(FrameIndex - 1) / ModelRate.AsDecimal();
					const double Distance = FVector::Dist(SampledTransforms[FrameIndex].GetLocation(), FirstLocation);
					const double Yaw = SampledTransforms[FrameIndex].Rotator().Yaw - FirstYaw;
					const bool bIsTurningOnTheSpot = (PreviousTime >= 0.5 && Time <= 1.5) || (PreviousTime >= 4.5 && Time <= 6.0);
					const double Step = FVector::Dist(SampledTransforms[FrameIndex].GetLocation(), SampledTransforms[FrameIndex - 1].GetLocation());
					if (!FMath::IsNearlyEqual(Distance, GetTestPathDistance(Time), 0.05) || !IsYawNear(Yaw, GetTestPathOffset(Time) - GetTestPathOffset(0.0), YawTolerance)
						|| (bIsTurningOnTheSpot && Step > StandingTolerance))
					{
						AddError(FString::Printf(TEXT("Model frame %d at %.0f fps: the character is %.4f cm along and turned %.3f degrees, the settings give %.4f cm and %.3f degrees, the step is %.5f cm"),
							FrameIndex, ModelRate.AsDecimal(), Distance, Yaw, GetTestPathDistance(Time), GetTestPathOffset(Time) - GetTestPathOffset(0.0), Step));
						break;
					}
				}
			}

			// The scripted readback reports the facing with the offset in it, per frame, and the turn of the whole path.
			const TSharedPtr<FJsonObject> PathJson = ParseJsonText(Subsystem->GetCharacterPath(Section, 1));
			const TArray<TSharedPtr<FJsonValue>>* PathSamples = nullptr;
			if (TestTrue(TEXT("GetCharacterPath returns samples"), PathJson.IsValid() && PathJson->TryGetArrayField(TEXT("samples"), PathSamples) && PathSamples && PathSamples->Num() > 190))
			{
				const TSharedPtr<FJsonObject> FirstSample = (*PathSamples)[0]->AsObject();
				const TSharedPtr<FJsonObject> MidTurnSample = (*PathSamples)[30]->AsObject();
				const TSharedPtr<FJsonObject> WalkSample = (*PathSamples)[90]->AsObject();
				if (TestTrue(TEXT("The samples are objects"), FirstSample.IsValid() && MidTurnSample.IsValid() && WalkSample.IsValid()))
				{
					const double FirstFacing = FirstSample->GetNumberField(TEXT("facing_yaw"));
					TestTrue(TEXT("GetCharacterPath reports half of the first turn at its middle frame"), IsYawNear(MidTurnSample->GetNumberField(TEXT("facing_yaw")) - FirstFacing, 45.0, 0.5));
					TestTrue(TEXT("GetCharacterPath reports the whole first turn while the character walks"), IsYawNear(WalkSample->GetNumberField(TEXT("facing_yaw")) - FirstFacing, 90.0, 0.5));
				}
				TestNearlyEqual(TEXT("GetCharacterPath reports the turn of the whole path"), PathJson->GetNumberField(TEXT("net_heading_change")), -90.0, 4.0);
			}

			// Undo takes the turn away with its track and brings the plain path back, redo brings the turn back.
			if (TestTrue(TEXT("The path with turns can be undone"), GEditor->UndoTransaction()))
			{
				TestTrue(TEXT("Undo restores the plain path and leaves no facing offset keys"), Section->GetRange() == PlainRange
					&& State->GetRailKeys(RailPositionPropertyName) == PlainRailKeys && State->GetRailKeys(FacingOffsetPropertyName).Ticks.IsEmpty());
				if (TestTrue(TEXT("The path with turns can be redone"), GEditor->RedoTransaction()))
				{
					TestTrue(TEXT("Redo restores the turns"), Section->GetRange() == TurnedRange && State->GetRailKeys(FacingOffsetPropertyName) == TurnKeys);
				}
			}

			// SetSectionRange moves the path one second later. The turn keys move with it.
			const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
			const int32 StartFrame = FFrameRate::TransformTime(FFrameTime(TurnedRange.GetLowerBoundValue()), TickResolution, DisplayRate).RoundToFrame().Value;
			const int32 EndFrame = FFrameRate::TransformTime(FFrameTime(TurnedRange.GetUpperBoundValue()), TickResolution, DisplayRate).RoundToFrame().Value;
			const int32 FramesPerSecond = FMath::RoundToInt32(DisplayRate.AsDecimal());
			if (TestFalse(TEXT("The section is moved one second later"), Subsystem->SetSectionRange(Section, StartFrame + FramesPerSecond, EndFrame + FramesPerSecond).IsEmpty()))
			{
				const FChannelKeys MovedKeys = State->GetRailKeys(FacingOffsetPropertyName);
				const FFrameNumber TickOffset = TickResolution.AsFrameNumber(1.0);
				bool bMovedWithSection = MovedKeys.Ticks.Num() == TurnKeys.Ticks.Num() && MovedKeys.Values == TurnKeys.Values;
				for (int32 KeyIndex = 0; KeyIndex < MovedKeys.Ticks.Num() && bMovedWithSection; ++KeyIndex)
				{
					bMovedWithSection = MovedKeys.Ticks[KeyIndex] == TurnKeys.Ticks[KeyIndex] + TickOffset;
				}
				TestTrue(TEXT("The turn keys move with the section"), bMovedWithSection);
				const UMovieSceneFloatTrack* MovedTrack = State->FindRailTrack(FacingOffsetPropertyName);
				TestTrue(TEXT("The facing offset section moves with the section"), MovedTrack && MovedTrack->GetAllSections().Num() == 1 && MovedTrack->GetAllSections()[0]
					&& MovedTrack->GetAllSections()[0]->GetRange() == Section->GetRange());
			}

			// A person deletes the facing offset track in Sequencer. The path stays whole: the character can be sampled and is
			// where the speed puts it on every frame.
			UMovieSceneFloatTrack* TrackToDelete = State->FindRailTrack(FacingOffsetPropertyName);
			if (TestNotNull(TEXT("The facing offset track is there to delete"), TrackToDelete) && TrackToDelete)
			{
				MovieScene->Modify();
				MovieScene->RemoveTrack(*TrackToDelete);
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemRemoved);
				if (TestTrue(TEXT("The character is sampled along the path without its facing offset track"),
						FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, SampledTransforms, FFrameRate(30, 1)))
					&& TestEqual(TEXT("The path without its facing offset track has every frame"), SampledTransforms.Num(), 195))
				{
					bool bIsPathWhole = true;
					for (int32 FrameIndex = 0; FrameIndex < SampledTransforms.Num() && bIsPathWhole; ++FrameIndex)
					{
						bIsPathWhole = FMath::IsNearlyEqual(FVector::Dist(SampledTransforms[FrameIndex].GetLocation(), SampledTransforms[0].GetLocation()),
							GetTestPathDistance(static_cast<double>(FrameIndex) / 30.0), 0.05);
					}
					TestTrue(TEXT("The path without its facing offset track moves the character as before"), bIsPathWhole);
				}
			}

			// A generation without a turn over a path that had one leaves no facing offset track, no keys and no offset on the rail.
			Straight->SetTurnAtStart(45.0, 0.5);
			Straight->SetTurnAtEnd(0.0);
			if (TestTrue(TEXT("The path generates again with a turn at its start"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				// The keys: the start, the two ends of the turn, the arrival and the end of the section, with the hold behind it.
				TestEqual(TEXT("A turn at the start alone has five keys"), State->GetRailKeys(FacingOffsetPropertyName).Ticks.Num(), 5);
				Rail->FacingYawOffset = 33.0f;
				Straight->SetTurnAtStart(0.0);
				TestTrue(TEXT("The path generates again without a turn"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError));
				TestNull(TEXT("A generation without a turn removes the facing offset track"), State->FindRailTrack(FacingOffsetPropertyName));
				TestEqual(TEXT("A generation without a turn takes the offset off the rail"), Rail->FacingYawOffset, 0.0f);
			}

			// A circle that faces its center and turns a quarter turn after it arrived: the turn starts from the facing of the mode.
			UAnimGenOfflineCircularTrajectoryGenerator* Circle = NewObject<UAnimGenOfflineCircularTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
			Circle->SetRadius(100.0);
			Circle->SetArcAngle(90.0);
			Circle->SetSnapToFrames(false);
			Circle->GetSpeedProfile().Speed = 0.5 * UE_DOUBLE_PI * 100.0;
			Circle->SetFacing(EAnimGenOfflineTrajectoryFacing::TowardCenter);
			Circle->SetTurnAtEnd(90.0, 1.0);
			Section->SetTrajectoryGenerator(Circle, false);
			if (TestTrue(TEXT("The circle with a turn at its end generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError))
				&& TestTrue(TEXT("The character is sampled along the circle"), FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, SampledTransforms, FFrameRate(30, 1)))
				&& TestEqual(TEXT("The circle takes one second and its turn another"), SampledTransforms.Num(), 60))
			{
				// Facing the center the character turns a quarter turn with the circle, then a quarter turn more on the spot.
				TestTrue(TEXT("The character turns with the circle while it moves"), IsYawNear(SampledTransforms[15].Rotator().Yaw - SampledTransforms[0].Rotator().Yaw, 45.0, 2.0));
				TestTrue(TEXT("The turn at the end starts from the facing the character arrives with"),
					IsYawNear(SampledTransforms[45].Rotator().Yaw - SampledTransforms[0].Rotator().Yaw, 90.0 + 45.0, 0.5));
				TestTrue(TEXT("The character stands while it turns at the end"),
					FVector::Dist(SampledTransforms[59].GetLocation(), SampledTransforms[31].GetLocation()) < StandingTolerance);
			}

			// A turn that is too fast is refused by a script call before anything changes.
			const FChannelKeys KeysBeforeRefusal = State->GetRailKeys(FacingOffsetPropertyName);
			// A script error raised outside a script logs its message and an empty script call stack.
			AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
			AddExpectedMessagePlain(TEXT("degrees per second"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A script that asks for a turn above the rate limit is refused"),
				Subsystem->GenerateTrajectory(Section, nullptr, TEXT("{\"TurnAngleAtEnd\": 360, \"TurnDurationAtEnd\": 0.5}")).IsEmpty());
			TestTrue(TEXT("A refused turn changes neither the settings nor the keys"), Circle->GetTurnAngleAtEnd() == 90.0 && State->GetRailKeys(FacingOffsetPropertyName) == KeysBeforeRefusal);

			// Property JSON brings a number into its range as the details panel does, so an angle beyond a full turn arrives as a full turn.
			TestFalse(TEXT("SetTrajectoryGeneratorProperties takes turn angles beyond a full turn"), Subsystem->SetTrajectoryGeneratorProperties(Section,
				TEXT("{\"TurnAngleAtStart\": 3000, \"TurnDurationAtStart\": 2, \"TurnAngleAtEnd\": -361, \"TurnDurationAtEnd\": 2}")).IsEmpty());
			const UAnimGenOfflineProceduralTrajectoryGenerator* FullTurnGenerator = Cast<UAnimGenOfflineProceduralTrajectoryGenerator>(Section->GetTrajectoryGenerator());
			TestTrue(TEXT("Turn angles beyond a full turn arrive as a full turn to their side"), FullTurnGenerator && FullTurnGenerator->GetTurnAngleAtStart() == 360.0
				&& FullTurnGenerator->GetTurnAngleAtEnd() == -360.0);

			// Removing the character takes the spline binding with all its tracks, the facing offset track among them.
			TestFalse(TEXT("The character is removed"), Subsystem->RemoveCharacter(Section, true).IsEmpty());
			bool bHasOffsetTrack = false;
			for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
			{
				for (const UMovieSceneTrack* Track : Binding.GetTracks())
				{
					const UMovieSceneFloatTrack* FloatTrack = Cast<UMovieSceneFloatTrack>(Track);
					bHasOffsetTrack |= FloatTrack && FloatTrack->GetPropertyName() == FacingOffsetPropertyName;
				}
			}
			TestFalse(TEXT("No facing offset track is left after the character is removed"), bHasOffsetTrack);
			return true;
		}));
	return true;
}

// 1. Create a plugin character in its own sequence, set Turn In Place by class and its settings by name, generate it and verify the duration, a standing turn at one rate, rail and offset keys.
// 2. Generate a left turn by class and JSON and verify its keys, then verify property JSON clamps angles beyond a full turn and a full turn is keyed.
// 3. Set a waypoint path without turn arguments and with turn seconds but no angle and verify the same two rail keys, range and no offset track.
// 4. Set a waypoint path with turns and verify the added time, four offset keys, the sampled distance and yaw, then verify a turn past the rate limit is refused and leaves the range.
// 5. Set a full turn at both ends and verify the added time and its keys, then verify turns past the angle limit at either end are refused and leave the range. Cleanup closes the sequence, resets the undo history, unregisters the test generator and restores suppression and live update.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryTurnScriptingTest, "Animation.AnimGenOffline.Core.Trajectory.TurnScripting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryTurnScriptingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::TrajectoryTurn;

	const TSharedRef<FTurnSequenceState> State = MakeShared<FTurnSequenceState>();
	if (!State->Initialize(*this, TEXT("LS_TrajectoryTurnScripting")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			const AAnimGenOfflineSplineActor* Rail = State->Creation.SplineActor.Get();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			UAnimGenOfflineScriptingSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
			const UMovieScene* MovieScene = State->Sequence->GetMovieScene();
			if (!TestNotNull(TEXT("Generator section exists"), Section) || !Section || !TestNotNull(TEXT("Rail exists"), Rail) || !Rail
				|| !TestNotNull(TEXT("Movie scene exists"), MovieScene) || !MovieScene || !TestTrue(TEXT("Sequencer exists"), Sequencer.IsValid())
				|| !TestNotNull(TEXT("Scripting subsystem exists"), Subsystem) || !Subsystem)
			{
				return true;
			}
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameNumber StartTick = TickResolution.AsFrameNumber(0.5);
			Section->SetRange(TRange<FFrameNumber>(StartTick, StartTick + TickResolution.AsFrameNumber(4.0)));
			TArray<FTransform> SampledTransforms;

			// Turn In Place by class and by property names: half a turn in a section of 3 seconds with half a second of hold on
			// both sides. The character stays where it is and turns 90 degrees per second between the holds.
			const UAnimGenOfflineTrajectoryGenerator* SetGenerator = Subsystem->SetTrajectoryGenerator(Section, UAnimGenOfflineTurnTrajectoryGenerator::StaticClass());
			TestTrue(TEXT("SetTrajectoryGenerator takes the Turn In Place class"), SetGenerator && SetGenerator->IsA<UAnimGenOfflineTurnTrajectoryGenerator>());
			TestFalse(TEXT("The settings of Turn In Place are set by name"), Subsystem->SetTrajectoryGeneratorProperties(Section,
				TEXT("{\"TurnAngle\": 180, \"Mode\": \"Duration\", \"Duration\": 3, \"HoldDurationAtStart\": 0.5, \"HoldDurationAtEnd\": 0.5}")).IsEmpty());
			const UAnimGenOfflineTurnTrajectoryGenerator* Turn = Cast<UAnimGenOfflineTurnTrajectoryGenerator>(Section->GetTrajectoryGenerator());
			TestTrue(TEXT("The settings arrive on the generator"), Turn && Turn->GetTurnAngle() == 180.0 && Turn->GetMode() == EAnimGenOfflineTurnTiming::Duration
				&& Turn->GetDuration() == 3.0 && Turn->GetHoldDurationAtStart() == 0.5 && Turn->GetHoldDurationAtEnd() == 0.5);
			TestTrue(TEXT("The settings of Turn In Place are read by name"), Subsystem->GetTrajectoryGeneratorProperties(Section).Contains(TEXT("TurnAngle")));
			if (TestFalse(TEXT("GenerateTrajectory runs Turn In Place"), Subsystem->GenerateTrajectory(Section).IsEmpty())
				&& TestTrue(TEXT("The section takes the duration of the turn"), Section->GetRange() == FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, 3.0))
				&& TestTrue(TEXT("The character is sampled while it turns in place"), FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, SampledTransforms, FFrameRate(30, 1)))
				&& TestEqual(TEXT("One sample per model frame of the turn in place"), SampledTransforms.Num(), 90))
			{
				bool bIsTurnRight = true;
				for (int32 FrameIndex = 0; FrameIndex < SampledTransforms.Num() && bIsTurnRight; ++FrameIndex)
				{
					const double Time = static_cast<double>(FrameIndex) / 30.0;
					const double ExpectedYaw = 90.0 * FMath::Clamp(Time - 0.5, 0.0, 2.0);
					bIsTurnRight = FVector::Dist(SampledTransforms[FrameIndex].GetLocation(), SampledTransforms[0].GetLocation()) < StandingTolerance
						&& IsYawNear(SampledTransforms[FrameIndex].Rotator().Yaw - SampledTransforms[0].Rotator().Yaw, ExpectedYaw, YawTolerance);
				}
				TestTrue(TEXT("The character stays in its place and turns at one rate between the holds"), bIsTurnRight);
				TestTrue(TEXT("A turn in place holds the rail at the start of its spline"), State->GetRailKeys(RailPositionPropertyName).Values == TArray<float>({0.0f, 0.0f}));
				TestEqual(TEXT("A turn in place has four facing offset keys"), State->GetRailKeys(FacingOffsetPropertyName).Ticks.Num(), 4);
			}

			// Turn In Place by class and JSON in one call, to the left this time. The section keeps its generator, so the holds stay.
			TestFalse(TEXT("GenerateTrajectory takes the Turn In Place class and its settings"),
				Subsystem->GenerateTrajectory(Section, UAnimGenOfflineTurnTrajectoryGenerator::StaticClass(), TEXT("{\"TurnAngle\": -90, \"Mode\": \"SectionLength\"}")).IsEmpty());
			const FChannelKeys LeftTurnKeys = State->GetRailKeys(FacingOffsetPropertyName);
			TestTrue(TEXT("A turn to the left ends a quarter turn to the left"), LeftTurnKeys.Values == TArray<float>({0.0f, 0.0f, -90.0f, -90.0f}));

			// Property JSON brings a number into its range as the details panel does, so an angle beyond a full turn arrives as a full turn.
			TestFalse(TEXT("SetTrajectoryGeneratorProperties takes an angle beyond a full turn to the right"),
				Subsystem->SetTrajectoryGeneratorProperties(Section, TEXT("{\"TurnAngle\": 361}")).IsEmpty());
			const UAnimGenOfflineTurnTrajectoryGenerator* FullTurn = Cast<UAnimGenOfflineTurnTrajectoryGenerator>(Section->GetTrajectoryGenerator());
			TestTrue(TEXT("An angle beyond a full turn to the right arrives as a full turn"), FullTurn && FullTurn->GetTurnAngle() == 360.0);
			TestFalse(TEXT("SetTrajectoryGeneratorProperties takes an angle beyond a full turn to the left"),
				Subsystem->SetTrajectoryGeneratorProperties(Section, TEXT("{\"TurnAngle\": -3000}")).IsEmpty());
			FullTurn = Cast<UAnimGenOfflineTurnTrajectoryGenerator>(Section->GetTrajectoryGenerator());
			TestTrue(TEXT("An angle beyond a full turn to the left arrives as a full turn to the left"), FullTurn && FullTurn->GetTurnAngle() == -360.0);
			if (TestFalse(TEXT("GenerateTrajectory runs a full turn in place"), Subsystem->GenerateTrajectory(Section).IsEmpty()))
			{
				TestTrue(TEXT("A full turn to the left ends a full turn to the left"),
					State->GetRailKeys(FacingOffsetPropertyName).Values == TArray<float>({0.0f, 0.0f, -360.0f, -360.0f}));
			}

			// A waypoint path as it was called before the turn arguments existed: 300 cm along world X at 100 cm/s. Two rail keys,
			// three seconds, and no facing offset track where the turn in place had one.
			const TArray<FVector> WorldPoints = {FVector(0.0, 0.0, 0.0), FVector(300.0, 0.0, 0.0)};
			TestFalse(TEXT("SetCharacterPath runs without the turn arguments"),
				Subsystem->SetCharacterPath(Section, WorldPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false).IsEmpty());
			const FChannelKeys PlainKeys = State->GetRailKeys(RailPositionPropertyName);
			const TRange<FFrameNumber> PlainRange = Section->GetRange();
			TestTrue(TEXT("A waypoint path without turns takes its 3 seconds"), PlainRange == FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, 3.0));
			TestTrue(TEXT("A waypoint path without turns has its two rail keys"), PlainKeys.Ticks.Num() == 2 && PlainKeys.Ticks[0] == PlainRange.GetLowerBoundValue()
				&& PlainKeys.Ticks[1] == PlainRange.GetUpperBoundValue() && PlainKeys.Values[0] == 0.0f && PlainKeys.Values[1] == 1.0f);
			TestNull(TEXT("A waypoint path without turns has no facing offset track"), State->FindRailTrack(FacingOffsetPropertyName));
			TestEqual(TEXT("A waypoint path without turns leaves the rail without an offset"), Rail->FacingYawOffset, 0.0f);

			// Turn seconds without an angle are no turn: the same keys and the same range, bit for bit.
			TestFalse(TEXT("SetCharacterPath runs with turn seconds and no angle"),
				Subsystem->SetCharacterPath(Section, WorldPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 0.0f, 5.0f, 0.0f, 7.0f).IsEmpty());
			TestTrue(TEXT("Turn seconds without an angle change nothing"), State->GetRailKeys(RailPositionPropertyName) == PlainKeys && Section->GetRange() == PlainRange
				&& State->FindRailTrack(FacingOffsetPropertyName) == nullptr);

			// With the turn arguments: a quarter turn in a second before the walk and a quarter turn back in two seconds after.
			if (TestFalse(TEXT("SetCharacterPath runs with turns"),
					Subsystem->SetCharacterPath(Section, WorldPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 90.0f, 1.0f, -90.0f, 2.0f).IsEmpty())
				&& TestTrue(TEXT("The turns add their time to the waypoint path"), Section->GetRange() == FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, 6.0))
				&& TestTrue(TEXT("The character is sampled along the waypoint path with turns"), FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, SampledTransforms, FFrameRate(30, 1)))
				&& TestEqual(TEXT("One sample per model frame of the waypoint path"), SampledTransforms.Num(), 180))
			{
				TestEqual(TEXT("The turns of a waypoint path have four keys"), State->GetRailKeys(FacingOffsetPropertyName).Ticks.Num(), 4);
				bool bIsPathRight = true;
				for (int32 FrameIndex = 0; FrameIndex < SampledTransforms.Num() && bIsPathRight; ++FrameIndex)
				{
					const double Time = static_cast<double>(FrameIndex) / 30.0;
					const double ExpectedDistance = 100.0 * FMath::Clamp(Time - 1.0, 0.0, 3.0);
					const double ExpectedYaw = 90.0 * FMath::Clamp(Time, 0.0, 1.0) - 45.0 * FMath::Clamp(Time - 4.0, 0.0, 2.0);
					bIsPathRight = FMath::IsNearlyEqual(FVector::Dist(SampledTransforms[FrameIndex].GetLocation(), SampledTransforms[0].GetLocation()), ExpectedDistance, 0.05)
						&& IsYawNear(SampledTransforms[FrameIndex].Rotator().Yaw - SampledTransforms[0].Rotator().Yaw, ExpectedYaw, YawTolerance);
				}
				TestTrue(TEXT("The character turns, walks the waypoint path and turns back"), bIsPathRight);
			}

			// A turn above the rate limit is refused before the section changes.
			const TRange<FFrameNumber> RangeBeforeRefusal = Section->GetRange();
			// A script error raised outside a script logs its message and an empty script call stack.
			AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
			AddExpectedMessagePlain(TEXT("degrees per second"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("SetCharacterPath refuses a turn above the rate limit"),
				Subsystem->SetCharacterPath(Section, WorldPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 360.0f, 0.5f, 0.0f, 1.0f).IsEmpty());
			TestTrue(TEXT("A refused waypoint turn leaves the section as it was"), Section->GetRange() == RangeBeforeRefusal);

			// The angle limit is one full turn to either side: a full turn at both ends is a path, a degree more is refused
			// before the section changes.
			if (TestFalse(TEXT("SetCharacterPath runs with a full turn at both ends"),
					Subsystem->SetCharacterPath(Section, WorldPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 360.0f, 2.0f, -360.0f, 2.0f).IsEmpty()))
			{
				TestTrue(TEXT("The full turns add their time to the waypoint path"), Section->GetRange() == FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, 7.0));
				TestTrue(TEXT("The full turns of a waypoint path are keyed as full turns"),
					State->GetRailKeys(FacingOffsetPropertyName).Values == TArray<float>({-360.0f, 0.0f, 0.0f, -360.0f}));
			}
			const TRange<FFrameNumber> RangeBeforeAngleRefusal = Section->GetRange();
			AddExpectedMessagePlain(TEXT("between -360 and 360 degrees"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2);
			TestTrue(TEXT("SetCharacterPath refuses a turn at the start beyond a full turn"),
				Subsystem->SetCharacterPath(Section, WorldPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 361.0f, 2.0f, 0.0f, 1.0f).IsEmpty());
			TestTrue(TEXT("SetCharacterPath refuses a turn at the end beyond a full turn to the left"),
				Subsystem->SetCharacterPath(Section, WorldPoints, 100.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, 0.0f, 1.0f, -361.0f, 2.0f).IsEmpty());
			TestTrue(TEXT("A refused waypoint angle leaves the section as it was"), Section->GetRange() == RangeBeforeAngleRefusal);
			return true;
		}));
	return true;
}

// 1. Build three root animations in memory: a turn on the spot then a walk, a slow creep with a quick pivot, and a walk with one yaw. Create a plugin character in its own sequence.
// 2. Generate an imported trajectory from each and verify the first gets facing offset keys and two spline points and the third no offset track.
// 3. Move the rail to its position and offset keys at every sample and verify the mount has the location and yaw of the root.
// 4. Cleanup closes the sequence, resets the undo history, unregisters the test generator, restores suppression and live update and releases the animations.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryImportedTurnTest, "Animation.AnimGenOffline.Core.Trajectory.ImportedTurn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryImportedTurnTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::TrajectoryTurn;

	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
	if (!TestNotNull(TEXT("Plugin mesh loads"), Mesh) || !Mesh || !TestNotNull(TEXT("Plugin mesh has a skeleton"), Mesh->GetSkeleton()))
	{
		return false;
	}

	// Three sources of 91 samples. A root that stands and turns a quarter turn in a second, then walks 300 cm. A root that
	// creeps 1 cm per sample and pivots 120 degrees within three samples. A root that walks a line with one yaw.
	const TSharedRef<FTurnSequenceState> State = MakeShared<FTurnSequenceState>();
	TArray<FVector> RootPositions;
	TArray<FQuat> RootRotations;
	RootPositions.SetNumUninitialized(91);
	RootRotations.SetNumUninitialized(91);
	for (int32 SampleIndex = 0; SampleIndex < 91; ++SampleIndex)
	{
		RootPositions[SampleIndex] = FVector(0.0, 5.0 * static_cast<double>(FMath::Max(SampleIndex - 30, 0)), 0.0);
		RootRotations[SampleIndex] = FQuat(FVector::UpVector, FMath::DegreesToRadians(3.0 * static_cast<double>(FMath::Min(SampleIndex, 30))));
	}
	State->Animations.Emplace(MakeRootAnimation(*Mesh, RootPositions, RootRotations));
	for (int32 SampleIndex = 0; SampleIndex < 91; ++SampleIndex)
	{
		RootPositions[SampleIndex] = FVector(0.0, static_cast<double>(SampleIndex), 0.0);
		RootRotations[SampleIndex] = FQuat(FVector::UpVector, FMath::DegreesToRadians(40.0 * static_cast<double>(FMath::Clamp(SampleIndex - 40, 0, 3))));
	}
	State->Animations.Emplace(MakeRootAnimation(*Mesh, RootPositions, RootRotations));
	for (int32 SampleIndex = 0; SampleIndex < 91; ++SampleIndex)
	{
		RootPositions[SampleIndex] = FVector(0.0, 5.0 * static_cast<double>(SampleIndex), 0.0);
		RootRotations[SampleIndex] = FQuat(FVector::UpVector, FMath::DegreesToRadians(20.0));
	}
	State->Animations.Emplace(MakeRootAnimation(*Mesh, RootPositions, RootRotations));

	if (!State->Initialize(*this, TEXT("LS_ImportedTrajectoryTurn")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			AAnimGenOfflineSplineActor* Rail = State->Creation.SplineActor.Get();
			const UMovieScene* MovieScene = State->Sequence->GetMovieScene();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			if (!TestNotNull(TEXT("Generator section exists"), Section) || !Section || !TestNotNull(TEXT("Rail exists"), Rail) || !Rail
				|| !TestNotNull(TEXT("Movie scene exists"), MovieScene) || !MovieScene || !TestTrue(TEXT("Sequencer exists"), Sequencer.IsValid()))
			{
				return true;
			}
			const UCineSplineComponent* Spline = Rail->GetSplineComponent();
			const USceneComponent* Mount = Rail->GetDefaultAttachComponent();
			AActor* RailActor = Rail;
			if (!TestNotNull(TEXT("Spline exists"), Spline) || !Spline || !TestNotNull(TEXT("Rail mount exists"), Mount) || !Mount)
			{
				return true;
			}
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameNumber StartTick = TickResolution.AsFrameNumber(0.5);
			const FTransform RailToWorld = Spline->GetComponentTransform();
			const double RailYaw = RailToWorld.Rotator().Yaw;
			const double MaxPositionError = ReductionSettingsEnabled.MaxPositionError;
			const double MaxRotationError = ReductionSettingsEnabled.MaxRotationError;
			TArray<FTransform> RootTransforms;
			for (int32 AnimationIndex = 0; AnimationIndex < State->Animations.Num(); ++AnimationIndex)
			{
				UAnimSequence* Animation = State->Animations[AnimationIndex].Get();
				double SampleSpacing = 0.0;
				double Duration = 0.0;
				if (!TestNotNull(TEXT("Source animation exists"), Animation) || !Animation
					|| !TestTrue(TEXT("The root of the source is sampled"),
						UAnimGenOfflineImportedTrajectoryGenerator::SampleRootTransforms(*Animation, RootTransforms, -1.0, SampleSpacing, Duration))
					|| !TestTrue(TEXT("The source has samples a time apart"), RootTransforms.Num() >= 2 && SampleSpacing > 0.0))
				{
					continue;
				}
				Section->SetRange(TRange<FFrameNumber>(StartTick, StartTick + TickResolution.AsFrameNumber(4.0)));
				UAnimGenOfflineImportedTrajectoryGenerator* Imported = NewObject<UAnimGenOfflineImportedTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
				Imported->SetAnimSequence(TSoftObjectPtr<UAnimSequence>(Animation));
				Section->SetTrajectoryGenerator(Imported, false);
				FText GenerateError;
				if (!TestTrue(TEXT("The imported trajectory generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
				{
					AddError(GenerateError.ToString());
					continue;
				}
				const FMovieSceneFloatChannel* RailChannel = State->FindRailChannel(RailPositionPropertyName);
				const FMovieSceneFloatChannel* OffsetChannel = State->FindRailChannel(FacingOffsetPropertyName);
				if (!TestNotNull(TEXT("The rail position is keyed"), RailChannel) || !RailChannel)
				{
					continue;
				}
				if (AnimationIndex == 2)
				{
					TestNull(TEXT("A root that only turns as it travels gets no facing offset track"), State->FindRailTrack(FacingOffsetPropertyName));
					TestEqual(TEXT("A root that only turns as it travels leaves the rail without an offset"), Rail->FacingYawOffset, 0.0f);
				}
				else if (AnimationIndex == 0)
				{
					// The samples of the turn lie at one place. They are one spline point, the walk is the second, and the turn is
					// in the facing offset keys. The pivot of the second source moves, so its spline points carry it.
					TestTrue(TEXT("A root that turns while it stands gets facing offset keys"), OffsetChannel && OffsetChannel->GetNumKeys() >= 3);
					TestEqual(TEXT("A turn on the spot and a walk on one line are two spline points"), Spline->GetNumberOfSplinePoints(), 2);
				}

				// The rail is moved to its keys at the time of every sample. Its mount is where the root is and has its yaw.
				for (int32 SampleIndex = 0; SampleIndex < RootTransforms.Num(); ++SampleIndex)
				{
					const FFrameTime SampleTime(StartTick + ((static_cast<double>(SampleIndex) * SampleSpacing) * TickResolution).RoundToFrame());
					float Fraction = 0.0f;
					float Offset = 0.0f;
					RailChannel->Evaluate(SampleTime, Fraction);
					if (OffsetChannel)
					{
						OffsetChannel->Evaluate(SampleTime, Offset);
					}
					Rail->CurrentPositionOnRail = Fraction;
					Rail->FacingYawOffset = Offset;
					RailActor->Tick(0.0f);
					const FVector RootLocation = RailToWorld.TransformPosition(RootTransforms[SampleIndex].GetLocation());
					const double RootYaw = RailYaw + RootTransforms[SampleIndex].Rotator().Yaw;
					if (!Mount->GetComponentLocation().Equals(RootLocation, MaxPositionError + 0.02)
						|| !IsYawNear(Mount->GetComponentRotation().Yaw, RootYaw, 2.0 * MaxRotationError + 0.1))
					{
						AddError(FString::Printf(TEXT("Source %d, sample %d: the character is at %s with a yaw of %.3f, the sampled root at %s with %.3f"), AnimationIndex,
							SampleIndex, *Mount->GetComponentLocation().ToString(), Mount->GetComponentRotation().Yaw, *RootLocation.ToString(), FRotator::NormalizeAxis(RootYaw)));
						break;
					}
				}
				Rail->FacingYawOffset = 0.0f;
			}
			return true;
		}));
	return true;
}

// 1. Iterate the reflected properties of the Turn In Place, procedural and waypoint generators and of the rail actor.
// 2. Verify each class and every struct, enum and object type of its properties belongs to this plugin or the engine.
// 3. Verify the pose generator of the turn tests belongs to this plugin. No setup or cleanup is needed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryTurnOwnTypesTest, "Animation.AnimGenOffline.Core.Trajectory.TurnOwnTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryTurnOwnTypesTest::RunTest(const FString& Parameters)
{
	const UClass* Classes[] = {UAnimGenOfflineTurnTrajectoryGenerator::StaticClass(), UAnimGenOfflineProceduralTrajectoryGenerator::StaticClass(),
		UAnimGenOfflineWaypointTrajectoryGenerator::StaticClass(), AAnimGenOfflineSplineActor::StaticClass()};
	const auto IsOwnOrEnginePackage = [](const UObject* TypeObject)
	{
		const FString PackageName = TypeObject ? TypeObject->GetPackage()->GetName() : FString();
		return PackageName.IsEmpty() || PackageName.StartsWith(TEXT("/Script/AnimGenOffline")) || PackageName == TEXT("/Script/CoreUObject")
			|| PackageName == TEXT("/Script/Engine");
	};
	for (const UClass* Class : Classes)
	{
		if (!TestNotNull(TEXT("Class exists"), Class) || !Class)
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s belongs to this plugin"), *Class->GetName()), Class->GetPackage()->GetName().StartsWith(TEXT("/Script/AnimGenOffline")));
		for (TFieldIterator<FProperty> PropertyIterator(Class, EFieldIterationFlags::None); PropertyIterator; ++PropertyIterator)
		{
			const FProperty* Property = *PropertyIterator;
			const UObject* TypeObject = nullptr;
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				TypeObject = StructProperty->Struct;
			}
			else if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
			{
				TypeObject = EnumProperty->GetEnum();
			}
			else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
			{
				TypeObject = ObjectProperty->PropertyClass;
			}
			TestTrue(FString::Printf(TEXT("%s.%s has a type of this plugin or of the engine"), *Class->GetName(), *Property->GetName()), IsOwnOrEnginePackage(TypeObject));
		}
	}
	TestTrue(TEXT("The pose generator of the turn tests belongs to this plugin"),
		UAnimGenOfflineRegressionGenerator::StaticClass()->GetPackage()->GetName().StartsWith(TEXT("/Script/AnimGenOffline")));
	return true;
}

// 1. Create a plugin character on a rail in its own sequence, place the mount with a tick, then change the rail position without a tick, as a Sequencer bake does, and verify the mount stays.
// 2. Run every registered animation bake helper after the change, as a bake does after each evaluated frame, and verify the mount and the attached character move.
// 3. Tick the rail and verify the mount keeps the transform the helpers gave it, then set a facing offset and verify the helpers turn the mount by it.
// 4. Cleanup restores the rail values, closes the sequence, resets the undo history, unregisters the test generator and restores suppression and live update.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectorySplineBakeTest, "Animation.AnimGenOffline.Core.Trajectory.SplineBake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectorySplineBakeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::TrajectoryTurn;

	const TSharedRef<FTurnSequenceState> State = MakeShared<FTurnSequenceState>();
	if (!State->Initialize(*this, TEXT("LS_TrajectorySplineBake")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			AAnimGenOfflineSplineActor* Rail = State->Creation.SplineActor.Get();
			const AActor* Character = State->Creation.MainActor.Get();
			const UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			UMovieScene* MovieScene = Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
			if (!TestNotNull(TEXT("Rail exists"), Rail) || !Rail || !TestNotNull(TEXT("Character exists"), Character) || !Character
				|| !TestNotNull(TEXT("Movie scene exists"), MovieScene) || !MovieScene)
			{
				return true;
			}
			const USceneComponent* Mount = Rail->GetDefaultAttachComponent();
			if (!TestNotNull(TEXT("Rail mount exists"), Mount) || !Mount)
			{
				return true;
			}
			const float PreviousPosition = Rail->CurrentPositionOnRail;
			const float PreviousFacingYawOffset = Rail->FacingYawOffset;
			AActor* RailActor = Rail;
			Rail->CurrentPositionOnRail = 0.25f;
			Rail->FacingYawOffset = 0.0f;
			RailActor->Tick(0.0f);
			const FTransform MountAtStart = Mount->GetComponentTransform();
			const FVector CharacterAtStart = Character->GetActorLocation();

			Rail->CurrentPositionOnRail = 0.75f;
			TestTrue(TEXT("Without a tick the mount stays where it was"), Mount->GetComponentTransform().Equals(MountAtStart, 0.0));

			const TArray<IMovieSceneToolsAnimationBakeHelper*>& BakeHelpers = FMovieSceneToolsModule::Get().GetAnimationBakeHelpers();
			const auto RunBakeHelpers = [&BakeHelpers, MovieScene]()
			{
				for (IMovieSceneToolsAnimationBakeHelper* BakeHelper : BakeHelpers)
				{
					if (BakeHelper)
					{
						BakeHelper->PostEvaluation(MovieScene, FFrameNumber(0));
					}
				}
			};
			RunBakeHelpers();
			const FTransform MountAfterHelpers = Mount->GetComponentTransform();
			TestFalse(TEXT("The bake helpers move the mount to the new rail position"), MountAfterHelpers.GetLocation().Equals(MountAtStart.GetLocation(), 1.0));
			TestFalse(TEXT("The attached character moves with the mount"), Character->GetActorLocation().Equals(CharacterAtStart, 1.0));
			RailActor->Tick(0.0f);
			TestTrue(TEXT("A tick keeps the mount where the bake helpers placed it"), Mount->GetComponentTransform().Equals(MountAfterHelpers, UE_KINDA_SMALL_NUMBER));

			Rail->FacingYawOffset = 90.0f;
			RunBakeHelpers();
			const double TurnedYaw = FMath::FindDeltaAngleDegrees(MountAfterHelpers.Rotator().Yaw, Mount->GetComponentRotation().Yaw);
			TestTrue(TEXT("The bake helpers apply the facing offset"), FMath::IsNearlyEqual(TurnedYaw, 90.0, 0.01));

			Rail->CurrentPositionOnRail = PreviousPosition;
			Rail->FacingYawOffset = PreviousFacingYawOffset;
			RailActor->Tick(0.0f);
			return true;
		}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
