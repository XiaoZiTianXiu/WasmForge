// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AnimGenOfflineTrajectoryGeneratorTest.h"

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
#include "AnimGenOfflineTrajectoryLimits.h"
#include "AnimGenOfflineTrajectorySpeedProfile.h"
#include "AnimGenOfflineVersion.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CineSplineComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/SkeletalMesh.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tests/AutomationCommon.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::AnimGenOffline::Tests::TrajectoryGenerators
{
	// The rail position is a float, so a covered fraction of the path is only known to this precision.
	constexpr double FractionTolerance = 5.0e-7;

	// Positions in cm and angles in degrees that come out of double math.
	constexpr double ExactTolerance = 1.0e-6;

	// The speed of a normal walk, which is the default speed of the generators, in cm per second.
	constexpr double WalkSpeed = 138.889;

	// Saves an object as an asset does, with the values that differ from its defaults, and loads that data into another object.
	// With bAsOlderData the data counts as saved before TrajectorySpeedProfiles, which makes a generator convert it.
	bool SaveAndLoad(UObject& Source, UObject& Target, bool bAsOlderData)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes, true);
		FObjectAndNameAsStringProxyArchive Save(Writer, false);
		Source.Serialize(Save);
		FMemoryReader Reader(Bytes, true);
		FObjectAndNameAsStringProxyArchive Load(Reader, false);
		if (bAsOlderData)
		{
			Load.SetCustomVersion(FAnimGenOfflineVersion::GUID, FAnimGenOfflineVersion::ExplicitCharacterTarget, FName("Dev-AnimGenOffline"));
		}
		Target.Serialize(Load);
		return !Load.IsError();
	}

	// Loads an object with the properties of data saved before TrajectorySpeedProfiles into a current generator, as loading such a sequence does.
	void LoadLegacyData(FAutomationTestBase& Test, UObject& LegacyData, UObject& Generator)
	{
		Test.TestTrue(TEXT("The legacy data loads into the generator"), SaveAndLoad(LegacyData, Generator, true));
	}

	// The input of a build for a model that faces along Y on a path actor that is not rotated.
	FTrajectoryBuildInput MakeBuildInput(double SectionDurationSeconds, double FacingAxisYaw = 90.0, double PathActorWorldYaw = 0.0)
	{
		FTrajectoryBuildInput Input;
		Input.SectionDurationSeconds = SectionDurationSeconds;
		Input.DisplayRate = FFrameRate(30, 1);
		Input.FacingAxisYaw = FacingAxisYaw;
		Input.PathActorWorldYaw = PathActorWorldYaw;
		return Input;
	}

	// The yaw in the space of the path actor the character faces at a spline point, for a model that faces along FacingAxisYaw.
	double GetFacingYaw(const FTransform& SplinePoint, double FacingAxisYaw)
	{
		return FRotator::NormalizeAxis(SplinePoint.Rotator().Yaw + FacingAxisYaw);
	}

	bool IsYawNear(double ActualYaw, double ExpectedYaw, double Tolerance = 1.0e-4)
	{
		return FMath::Abs(FMath::FindDeltaAngleDegrees(ActualYaw, ExpectedYaw)) <= Tolerance;
	}

	// Solves a profile the test expects to exist and reports a failure with the reason the solver gave.
	bool SolveProfile(FAutomationTestBase& Test, const TCHAR* What, const FAnimGenOfflineTrajectorySpeedProfile& Settings, ETrajectorySpeedSolve Solve,
		double Distance, double Duration, FSolvedTrajectorySpeedProfile& OutProfile)
	{
		FString Error;
		const bool bSolved = SolveTrajectorySpeedProfile(Settings, Solve, Distance, Duration, OutProfile, Error);
		if (!bSolved)
		{
			Test.AddError(FString::Printf(TEXT("%s could not be solved. %s"), What, *Error));
		}
		return bSolved;
	}

	// What a generation changes, to compare before and after a generation that is refused.
	struct FPathSnapshot
	{
		TRange<FFrameNumber> SectionRange;
		TRange<FFrameNumber> AttachRange;
		FVector LastSplinePoint = FVector::ZeroVector;
		int32 NumSplinePoints = 0;
		int32 NumRailKeys = 0;
		int32 NumRailSections = 0;
		int32 NumUndoSteps = 0;
		bool bLocksOrientationToRail = false;

		bool operator==(const FPathSnapshot& Other) const
		{
			return SectionRange == Other.SectionRange && AttachRange == Other.AttachRange && LastSplinePoint.Equals(Other.LastSplinePoint, 1.0e-6)
				&& NumSplinePoints == Other.NumSplinePoints && NumRailKeys == Other.NumRailKeys && NumRailSections == Other.NumRailSections
				&& NumUndoSteps == Other.NumUndoSteps && bLocksOrientationToRail == Other.bLocksOrientationToRail;
		}
	};

	// A character with a spline in a sequence of its own, with automatic generation switched off while the test runs.
	struct FTrajectorySequenceState
	{
		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		bool bPreviousLiveUpdate = false;
		bool bLiveUpdateOverridden = false;
		bool bSuppressed = false;
		bool bRegistered = false;

		~FTrajectorySequenceState()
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

		// The channel that keys the rail position over the generator section, with the number of sections its track has.
		FMovieSceneFloatChannel* FindRailChannel(int32& OutNumRailSections) const
		{
			OutNumRailSections = 0;
			const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			const UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			const UMovieSceneFloatTrack* RailTrack = FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, Creation.SplineActorBinding, TEXT("CurrentPositionOnRail"));
			if (!RailTrack || !Section || !Section->HasStartFrame())
			{
				return nullptr;
			}
			OutNumRailSections = RailTrack->GetAllSections().Num();
			UMovieSceneFloatSection* RailSection = Cast<UMovieSceneFloatSection>(
				FAnimGenOfflineHelpers::FindActiveSectionAtFrame(RailTrack, Section->GetInclusiveStartFrame()));
			return RailSection ? RailSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0) : nullptr;
		}

		// The path the character has now and the number of undo steps the editor holds.
		FPathSnapshot TakeSnapshot() const
		{
			FPathSnapshot Snapshot;
			const UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			const UMovieScene3DAttachSection* AttachSection = Creation.AttachSection.Get();
			const AAnimGenOfflineSplineActor* Rail = Creation.SplineActor.Get();
			const UCineSplineComponent* Spline = Rail ? Rail->GetSplineComponent() : nullptr;
			if (!Section || !AttachSection || !Rail || !Spline)
			{
				return Snapshot;
			}
			Snapshot.SectionRange = Section->GetRange();
			Snapshot.AttachRange = AttachSection->GetRange();
			Snapshot.NumSplinePoints = Spline->GetNumberOfSplinePoints();
			Snapshot.LastSplinePoint = Spline->GetLocationAtSplinePoint(Snapshot.NumSplinePoints - 1, ESplineCoordinateSpace::Local);
			const FMovieSceneFloatChannel* RailChannel = FindRailChannel(Snapshot.NumRailSections);
			Snapshot.NumRailKeys = RailChannel ? RailChannel->GetNumKeys() : 0;
			Snapshot.NumUndoSteps = (GEditor && GEditor->Trans) ? GEditor->Trans->GetQueueLength() : 0;
			Snapshot.bLocksOrientationToRail = Rail->bLockOrientationToRail;
			return Snapshot;
		}
	};
}

// 1. Solve constant, ramped by time and by distance, start and end speed, held and over long ramp profiles for a duration and compare against hand values.
// 2. Sample the ramped profile and verify its speed is the rate of change of its distance at every time inside a phase.
// 3. Solve for the distance from speed and duration, also with a duration shorter than the ramps, and for the speed from distance and duration with ramps by time, by distance, filling the path and longer than the duration.
// 4. Solve a speed of zero after a start speed and a distance just above zero and verify both give a path.
// 5. Solve thirteen settings that make no path and verify each is refused with a reason. No cleanup, all data is local.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectorySpeedProfileMathTest, "Animation.AnimGenOffline.Core.Trajectory.SpeedProfileMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectorySpeedProfileMathTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::TrajectoryGenerators;

	FSolvedTrajectorySpeedProfile Profile;

	// A constant speed: 1000 cm at 250 cm/s takes 4 seconds.
	FAnimGenOfflineTrajectorySpeedProfile Constant;
	Constant.Speed = 250.0;
	if (SolveProfile(*this, TEXT("A constant speed"), Constant, ETrajectorySpeedSolve::Duration, 1000.0, 0.0, Profile))
	{
		TestNearlyEqual(TEXT("Constant speed duration"), Profile.GetDuration(), 4.0, ExactTolerance);
		TestNearlyEqual(TEXT("Constant speed distance"), Profile.GetDistance(), 1000.0, ExactTolerance);
		TestNearlyEqual(TEXT("Constant speed distance after one second"), Profile.GetDistanceAtTime(1.0), 250.0, ExactTolerance);
		TestNearlyEqual(TEXT("Constant speed at the start"), Profile.GetSpeedAtTime(0.0), 250.0, ExactTolerance);
		TestNearlyEqual(TEXT("Constant speed at the end"), Profile.GetSpeedAtTime(4.0, false), 250.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance before the start"), Profile.GetDistanceAtTime(-1.0), 0.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance after the end"), Profile.GetDistanceAtTime(10.0), 1000.0, ExactTolerance);
		TestFalse(TEXT("Ramps that fit are not shortened"), Profile.bRampsShortened);
	}

	// Speed up for 1 second and slow down for 2 seconds at 200 cm/s over 1000 cm: 100 cm, 700 cm in 3.5 seconds, 200 cm.
	FAnimGenOfflineTrajectorySpeedProfile Ramped;
	Ramped.Speed = 200.0;
	Ramped.AccelerationDuration = 1.0;
	Ramped.DecelerationDuration = 2.0;
	if (SolveProfile(*this, TEXT("Ramps by time"), Ramped, ETrajectorySpeedSolve::Duration, 1000.0, 0.0, Profile))
	{
		TestNearlyEqual(TEXT("Ramped duration"), Profile.GetDuration(), 6.5, ExactTolerance);
		TestNearlyEqual(TEXT("Ramped distance"), Profile.GetDistance(), 1000.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance halfway the speed up"), Profile.GetDistanceAtTime(0.5), 25.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed halfway the speed up"), Profile.GetSpeedAtTime(0.5), 100.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance at the end of the speed up"), Profile.GetDistanceAtTime(1.0), 100.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance at the start of the slow down"), Profile.GetDistanceAtTime(4.5), 800.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance halfway the slow down"), Profile.GetDistanceAtTime(5.5), 950.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed halfway the slow down"), Profile.GetSpeedAtTime(5.5), 100.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed at the end of the slow down"), Profile.GetSpeedAtTime(6.5, false), 0.0, ExactTolerance);

		// The speed is the rate of change of the distance at every time inside a phase.
		constexpr int32 NumSamples = 64;
		constexpr double TimeStep = 1.0e-4;
		for (int32 SampleIndex = 1; SampleIndex < NumSamples; ++SampleIndex)
		{
			const double Time = 6.5 * static_cast<double>(SampleIndex) / static_cast<double>(NumSamples) + 0.013;
			const double MeasuredSpeed = (Profile.GetDistanceAtTime(Time + TimeStep) - Profile.GetDistanceAtTime(Time - TimeStep)) / (2.0 * TimeStep);
			if (!FMath::IsNearlyEqual(MeasuredSpeed, Profile.GetSpeedAtTime(Time), 1.0e-3))
			{
				AddError(FString::Printf(TEXT("The speed at %.4f s is %.4f but the distance changes at %.4f cm/s"), Time, Profile.GetSpeedAtTime(Time), MeasuredSpeed));
			}
		}
	}

	// The same ramps given as distances solve to the same times.
	FAnimGenOfflineTrajectorySpeedProfile RampedByDistance;
	RampedByDistance.Speed = 200.0;
	RampedByDistance.RampUnit = EAnimGenOfflineTrajectoryRampUnit::Distance;
	RampedByDistance.AccelerationDistance = 100.0;
	RampedByDistance.DecelerationDistance = 200.0;
	if (SolveProfile(*this, TEXT("Ramps by distance"), RampedByDistance, ETrajectorySpeedSolve::Duration, 1000.0, 0.0, Profile))
	{
		TestNearlyEqual(TEXT("Speed up time from its distance"), Profile.Phases[FSolvedTrajectorySpeedProfile::AccelerationPhase].Duration, 1.0, ExactTolerance);
		TestNearlyEqual(TEXT("Slow down time from its distance"), Profile.Phases[FSolvedTrajectorySpeedProfile::DecelerationPhase].Duration, 2.0, ExactTolerance);
		TestNearlyEqual(TEXT("Duration with ramps by distance"), Profile.GetDuration(), 6.5, ExactTolerance);
	}

	// Start and end speeds above zero: 125 cm in the speed up, 300 cm in the slow down, 575 cm between them.
	FAnimGenOfflineTrajectorySpeedProfile Moving = Ramped;
	Moving.StartSpeed = 50.0;
	Moving.EndSpeed = 100.0;
	if (SolveProfile(*this, TEXT("Start and end speeds"), Moving, ETrajectorySpeedSolve::Duration, 1000.0, 0.0, Profile))
	{
		TestNearlyEqual(TEXT("Duration with start and end speeds"), Profile.GetDuration(), 1.0 + 575.0 / 200.0 + 2.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed at the first moment"), Profile.GetSpeedAtTime(0.0), 50.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed at the last moment"), Profile.GetSpeedAtTime(Profile.GetDuration(), false), 100.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance after the speed up"), Profile.GetDistanceAtTime(1.0), 125.0, ExactTolerance);
	}

	// Holds add standing time at both ends and no distance.
	FAnimGenOfflineTrajectorySpeedProfile Held = Ramped;
	Held.HoldDurationAtStart = 0.5;
	Held.HoldDurationAtEnd = 1.0;
	if (SolveProfile(*this, TEXT("Holds"), Held, ETrajectorySpeedSolve::Duration, 1000.0, 0.0, Profile))
	{
		TestNearlyEqual(TEXT("Duration with holds"), Profile.GetDuration(), 8.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance during the hold at the start"), Profile.GetDistanceAtTime(0.4), 0.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed during the hold at the start"), Profile.GetSpeedAtTime(0.25), 0.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance halfway the speed up after the hold"), Profile.GetDistanceAtTime(1.0), 25.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance during the hold at the end"), Profile.GetDistanceAtTime(7.5), 1000.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed during the hold at the end"), Profile.GetSpeedAtTime(7.5), 0.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed before the hold at the start ends"), Profile.GetSpeedAtTime(0.5, false), 0.0, ExactTolerance);
	}

	// Ramps that alone are longer than the path are shortened in proportion and still reach the speed.
	FAnimGenOfflineTrajectorySpeedProfile LongRamps;
	LongRamps.Speed = 200.0;
	LongRamps.AccelerationDuration = 4.0;
	LongRamps.DecelerationDuration = 4.0;
	if (SolveProfile(*this, TEXT("Ramps longer than the path"), LongRamps, ETrajectorySpeedSolve::Duration, 400.0, 0.0, Profile))
	{
		TestTrue(TEXT("Ramps longer than the path are reported as shortened"), Profile.bRampsShortened);
		TestNearlyEqual(TEXT("Shortened ramps cover the path"), Profile.GetDistance(), 400.0, ExactTolerance);
		TestNearlyEqual(TEXT("Shortened ramps duration"), Profile.GetDuration(), 4.0, ExactTolerance);
		TestNearlyEqual(TEXT("Shortened ramps leave no time at one speed"), Profile.Phases[FSolvedTrajectorySpeedProfile::CruisePhase].Duration, 0.0, ExactTolerance);
		TestNearlyEqual(TEXT("Shortened ramps still reach the speed"), Profile.GetSpeedAtTime(2.0), 200.0, ExactTolerance);
	}

	// Speed and duration given: 5 seconds at 200 cm/s with ramps of 1 second cover 100 + 600 + 100 cm.
	FAnimGenOfflineTrajectorySpeedProfile Timed;
	Timed.Speed = 200.0;
	Timed.AccelerationDuration = 1.0;
	Timed.DecelerationDuration = 1.0;
	if (SolveProfile(*this, TEXT("Speed and duration"), Timed, ETrajectorySpeedSolve::Distance, 0.0, 5.0, Profile))
	{
		TestNearlyEqual(TEXT("Distance from speed and duration"), Profile.GetDistance(), 800.0, ExactTolerance);
		TestNearlyEqual(TEXT("Duration is the given one"), Profile.GetDuration(), 5.0, ExactTolerance);
	}

	// A section too short for the ramps: 1 second for ramps of 2 seconds each gives two ramps of half a second.
	FAnimGenOfflineTrajectorySpeedProfile ShortSection = LongRamps;
	ShortSection.AccelerationDuration = 2.0;
	ShortSection.DecelerationDuration = 2.0;
	if (SolveProfile(*this, TEXT("A duration shorter than the ramps"), ShortSection, ETrajectorySpeedSolve::Distance, 0.0, 1.0, Profile))
	{
		TestTrue(TEXT("Ramps longer than the duration are reported as shortened"), Profile.bRampsShortened);
		TestNearlyEqual(TEXT("Shortened speed up time"), Profile.Phases[FSolvedTrajectorySpeedProfile::AccelerationPhase].Duration, 0.5, ExactTolerance);
		TestNearlyEqual(TEXT("Distance in a duration shorter than the ramps"), Profile.GetDistance(), 100.0, ExactTolerance);
		TestNearlyEqual(TEXT("Duration shorter than the ramps is kept"), Profile.GetDuration(), 1.0, ExactTolerance);
	}

	// Distance and duration given: the speed between the ramps is found, for ramps by time and by distance.
	FAnimGenOfflineTrajectorySpeedProfile Fitted = Timed;
	Fitted.Speed = 1.0;
	if (SolveProfile(*this, TEXT("Distance and duration with ramps by time"), Fitted, ETrajectorySpeedSolve::Speed, 800.0, 5.0, Profile))
	{
		TestNearlyEqual(TEXT("Speed found for ramps by time"), Profile.Phases[FSolvedTrajectorySpeedProfile::CruisePhase].StartSpeed, 200.0, ExactTolerance);
		TestNearlyEqual(TEXT("Fitted distance"), Profile.GetDistance(), 800.0, ExactTolerance);
		TestNearlyEqual(TEXT("Fitted duration"), Profile.GetDuration(), 5.0, ExactTolerance);
	}
	Fitted.RampUnit = EAnimGenOfflineTrajectoryRampUnit::Distance;
	Fitted.AccelerationDistance = 100.0;
	Fitted.DecelerationDistance = 100.0;
	if (SolveProfile(*this, TEXT("Distance and duration with ramps by distance"), Fitted, ETrajectorySpeedSolve::Speed, 800.0, 5.0, Profile))
	{
		TestNearlyEqual(TEXT("Speed found for ramps by distance"), Profile.Phases[FSolvedTrajectorySpeedProfile::CruisePhase].StartSpeed, 200.0, 1.0e-5);
		TestNearlyEqual(TEXT("Fitted distance with ramps by distance"), Profile.GetDistance(), 800.0, 1.0e-5);
		TestNearlyEqual(TEXT("Fitted duration with ramps by distance"), Profile.GetDuration(), 5.0, 1.0e-5);
	}

	// Ramps by distance that fill the whole path while it starts or ends at rest: 500 cm in 5 seconds leaves 200 cm/s
	// between two ramps of 250 cm, next to one ramp over the whole path, and between ramps longer than the path.
	struct FFilledCase
	{
		const TCHAR* What;
		double AccelerationDistance;
		double DecelerationDistance;
		double StartSpeed;
		double ExpectedSpeed;
	};
	const FFilledCase FilledCases[] = {
		{TEXT("Two ramps of half the path"), 250.0, 250.0, 0.0, 200.0},
		{TEXT("A speed up over the whole path"), 500.0, 0.0, 0.0, 200.0},
		{TEXT("A slow down over the whole path"), 0.0, 500.0, 0.0, 200.0},
		{TEXT("Ramps longer than the path"), 400.0, 400.0, 0.0, 200.0},
		{TEXT("Ramps that leave 2 cm at one speed"), 249.0, 249.0, 0.0, 199.6},
		{TEXT("A speed up over the whole path from a start speed"), 500.0, 0.0, 50.0, 150.0}
	};
	for (const FFilledCase& FilledCase : FilledCases)
	{
		FAnimGenOfflineTrajectorySpeedProfile Filled;
		Filled.RampUnit = EAnimGenOfflineTrajectoryRampUnit::Distance;
		Filled.AccelerationDistance = FilledCase.AccelerationDistance;
		Filled.DecelerationDistance = FilledCase.DecelerationDistance;
		Filled.StartSpeed = FilledCase.StartSpeed;
		if (SolveProfile(*this, FilledCase.What, Filled, ETrajectorySpeedSolve::Speed, 500.0, 5.0, Profile))
		{
			TestNearlyEqual(FilledCase.What, Profile.Phases[FSolvedTrajectorySpeedProfile::CruisePhase].StartSpeed, FilledCase.ExpectedSpeed, 1.0e-5);
			TestNearlyEqual(TEXT("Filled path distance"), Profile.GetDistance(), 500.0, 1.0e-5);
			TestNearlyEqual(TEXT("Filled path duration"), Profile.GetDuration(), 5.0, 1.0e-5);
		}
	}

	// Ramps by time longer than the duration are shortened to fill it, and the speed between them covers the distance:
	// 800 cm in 5 seconds with two ramps of 2.5 seconds from and to rest peak at 320 cm/s.
	FAnimGenOfflineTrajectorySpeedProfile FittedLongRamps;
	FittedLongRamps.AccelerationDuration = 4.0;
	FittedLongRamps.DecelerationDuration = 4.0;
	if (SolveProfile(*this, TEXT("Distance and duration with ramps longer than the duration"), FittedLongRamps, ETrajectorySpeedSolve::Speed, 800.0, 5.0, Profile))
	{
		TestTrue(TEXT("Fitted ramps longer than the duration are reported as shortened"), Profile.bRampsShortened);
		TestNearlyEqual(TEXT("Speed found between shortened ramps"), Profile.GetSpeedAtTime(2.5), 320.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance between shortened ramps"), Profile.GetDistance(), 800.0, ExactTolerance);
		TestNearlyEqual(TEXT("Duration between shortened ramps"), Profile.GetDuration(), 5.0, ExactTolerance);
	}

	// A speed of zero is a path when the duration is given and the path starts at a speed: 2 seconds from 100 cm/s to rest
	// cover 100 cm, and the character stands for the 3 seconds that are left.
	FAnimGenOfflineTrajectorySpeedProfile ComesToRest;
	ComesToRest.Speed = 0.0;
	ComesToRest.StartSpeed = 100.0;
	ComesToRest.AccelerationDuration = 2.0;
	if (SolveProfile(*this, TEXT("A speed of zero after a start speed"), ComesToRest, ETrajectorySpeedSolve::Distance, 0.0, 5.0, Profile))
	{
		TestNearlyEqual(TEXT("Distance of a path that comes to rest"), Profile.GetDistance(), 100.0, ExactTolerance);
		TestNearlyEqual(TEXT("Distance halfway to rest"), Profile.GetDistanceAtTime(1.0), 75.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed halfway to rest"), Profile.GetSpeedAtTime(1.0), 50.0, ExactTolerance);
		TestNearlyEqual(TEXT("Speed at rest"), Profile.GetSpeedAtTime(4.0), 0.0, ExactTolerance);
		TestNearlyEqual(TEXT("Duration of a path that comes to rest"), Profile.GetDuration(), 5.0, ExactTolerance);
	}

	// The shortest distance that counts as a path still solves. Whether its section has a frame is the generator's question.
	FAnimGenOfflineTrajectorySpeedProfile Tiny;
	Tiny.Speed = 100.0;
	if (SolveProfile(*this, TEXT("A distance just above zero"), Tiny, ETrajectorySpeedSolve::Duration, 2.0e-4, 0.0, Profile))
	{
		TestNearlyEqual(TEXT("Distance just above zero"), Profile.GetDistance(), 2.0e-4, 1.0e-12);
		TestNearlyEqual(TEXT("Duration of a distance just above zero"), Profile.GetDuration(), 2.0e-6, 1.0e-12);
	}

	// Values that cannot make a path are refused with a reason.
	struct FRefusedCase
	{
		const TCHAR* What;
		FAnimGenOfflineTrajectorySpeedProfile Settings;
		ETrajectorySpeedSolve Solve;
		double Distance;
		double Duration;
	};
	const double NotANumber = FMath::Sqrt(-1.0);
	TArray<FRefusedCase> RefusedCases;
	RefusedCases.Reserve(13);
	FAnimGenOfflineTrajectorySpeedProfile Refused;
	Refused.Speed = 0.0;
	RefusedCases.Add({TEXT("A speed of zero cannot decide a duration"), Refused, ETrajectorySpeedSolve::Duration, 100.0, 0.0});
	RefusedCases.Add({TEXT("A speed of zero covers no distance"), Refused, ETrajectorySpeedSolve::Distance, 0.0, 5.0});
	Refused.Speed = NotANumber;
	RefusedCases.Add({TEXT("A speed that is not a number"), Refused, ETrajectorySpeedSolve::Duration, 100.0, 0.0});
	Refused.Speed = -100.0;
	RefusedCases.Add({TEXT("A negative speed"), Refused, ETrajectorySpeedSolve::Duration, 100.0, 0.0});
	Refused = Constant;
	RefusedCases.Add({TEXT("A distance of zero"), Refused, ETrajectorySpeedSolve::Duration, 0.0, 0.0});
	RefusedCases.Add({TEXT("A distance that is not a number"), Refused, ETrajectorySpeedSolve::Duration, NotANumber, 0.0});
	RefusedCases.Add({TEXT("A distance beyond the limit"), Refused, ETrajectorySpeedSolve::Duration, MaxTrajectoryPathLength * 2.0, 0.0});
	RefusedCases.Add({TEXT("A duration beyond the limit"), Refused, ETrajectorySpeedSolve::Distance, 0.0, MaxTrajectoryDurationSeconds * 2.0});
	Refused.Speed = 1000.0;
	RefusedCases.Add({TEXT("A speed and duration that cover more than the limit"), Refused, ETrajectorySpeedSolve::Distance, 0.0, MaxTrajectoryDurationSeconds});
	Refused.AccelerationDuration = -1.0;
	RefusedCases.Add({TEXT("A negative acceleration time"), Refused, ETrajectorySpeedSolve::Duration, 100.0, 0.0});
	Refused = Constant;
	Refused.HoldDurationAtStart = 2.0;
	Refused.HoldDurationAtEnd = 3.0;
	RefusedCases.Add({TEXT("Holds that take the whole duration"), Refused, ETrajectorySpeedSolve::Distance, 0.0, 5.0});
	Refused = Timed;
	Refused.StartSpeed = 1000.0;
	Refused.EndSpeed = 1000.0;
	RefusedCases.Add({TEXT("Start and end speeds that overshoot the distance"), Refused, ETrajectorySpeedSolve::Speed, 100.0, 5.0});
	Refused = Constant;
	Refused.RampUnit = EAnimGenOfflineTrajectoryRampUnit::Distance;
	Refused.AccelerationDistance = 250.0;
	Refused.DecelerationDistance = 250.0;
	Refused.StartSpeed = 300.0;
	Refused.EndSpeed = 300.0;
	RefusedCases.Add({TEXT("Ramps over the whole path that are faster than the duration at any speed"), Refused, ETrajectorySpeedSolve::Speed, 500.0, 5.0});
	for (const FRefusedCase& RefusedCase : RefusedCases)
	{
		FString Error;
		const bool bSolved = SolveTrajectorySpeedProfile(RefusedCase.Settings, RefusedCase.Solve, RefusedCase.Distance, RefusedCase.Duration, Profile, Error);
		TestFalse(RefusedCase.What, bSolved);
		TestFalse(FString::Printf(TEXT("%s gives a reason"), RefusedCase.What), Error.IsEmpty());
	}
	return true;
}

// 1. Solve a profile with a hold, a speed up from a start speed, a cruise, a slow down and a hold, and write its rail keys over a channel with a stale key, for three section starts.
// 2. Verify one cubic key with broken tangents per phase boundary, the end values 0 and 1, and the arrive and leave tangents of the jump after the hold.
// 3. Evaluate the channel on the frames of four display rates and verify the fraction and the distance per frame follow the profile.
// 4. Write the same profile at five other tick resolutions and verify the frames of three rates follow the profile.
// 5. Write a constant speed and verify two keys on a straight line, and that an empty range writes nothing. No cleanup, the channels are local.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryRailKeysTest, "Animation.AnimGenOffline.Core.Trajectory.RailKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryRailKeysTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::TrajectoryGenerators;

	// Stand 0.5 s, speed up 1 s from 50 cm/s, move 2 s at 200 cm/s, slow down 1 s to a stop, stand 0.5 s: 5 seconds and 625 cm.
	FAnimGenOfflineTrajectorySpeedProfile Settings;
	Settings.Speed = 200.0;
	Settings.StartSpeed = 50.0;
	Settings.AccelerationDuration = 1.0;
	Settings.DecelerationDuration = 1.0;
	Settings.HoldDurationAtStart = 0.5;
	Settings.HoldDurationAtEnd = 0.5;
	FSolvedTrajectorySpeedProfile Profile;
	if (!SolveProfile(*this, TEXT("The keyed profile"), Settings, ETrajectorySpeedSolve::Distance, 0.0, 5.0, Profile))
	{
		return false;
	}
	const double TotalDistance = Profile.GetDistance();
	TestNearlyEqual(TEXT("Keyed profile distance"), TotalDistance, 125.0 + 400.0 + 100.0, ExactTolerance);

	const FFrameRate TickResolution(24000, 1);
	const int32 StartSeconds[] = {0, 3, -2};
	const FFrameRate DisplayRates[] = {FFrameRate(24, 1), FFrameRate(30, 1), FFrameRate(60, 1), FFrameRate(30000, 1001)};
	const double ExpectedKeySeconds[] = {0.0, 0.5, 1.5, 3.5, 4.5, 5.0};
	for (const int32 StartSecond : StartSeconds)
	{
		const FFrameNumber FirstTick = TickResolution.AsFrameNumber(static_cast<double>(StartSecond));
		const FFrameNumber LastTick = FirstTick + TickResolution.AsFrameNumber(5.0);
		FMovieSceneFloatChannel Channel;
		Channel.SetTickResolution(TickResolution);
		Channel.AddLinearKey(FirstTick + 77, 0.25f);
		if (!TestTrue(TEXT("The rail keys are written"), Profile.WriteRailKeys(Channel, FirstTick, LastTick, TickResolution)))
		{
			continue;
		}

		const TArrayView<const FFrameNumber> KeyTimes = Channel.GetTimes();
		const TArrayView<const FMovieSceneFloatValue> KeyValues = Channel.GetValues();
		if (!TestEqual(TEXT("One key per phase boundary and none left from before"), KeyTimes.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedKeySeconds))))
		{
			continue;
		}
		for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
		{
			TestEqual(TEXT("Key tick"), KeyTimes[KeyIndex].Value, (FirstTick + TickResolution.AsFrameNumber(ExpectedKeySeconds[KeyIndex])).Value);
			TestTrue(TEXT("Keys are cubic with broken tangents"), KeyValues[KeyIndex].InterpMode == RCIM_Cubic && KeyValues[KeyIndex].TangentMode == RCTM_Break);
		}
		TestEqual(TEXT("The first key is at the start of the path"), KeyValues[0].Value, 0.0f);
		TestEqual(TEXT("The last key is at the end of the path"), KeyValues.Last().Value, 1.0f);

		// The hold ends in a jump to the start speed, so that key arrives flat and leaves with the start speed.
		const double TangentScale = 1.0 / (TotalDistance * TickResolution.AsDecimal());
		TestNearlyEqual(TEXT("Arrive tangent after the hold"), static_cast<double>(KeyValues[1].Tangent.ArriveTangent), 0.0, 1.0e-12);
		TestNearlyEqual(TEXT("Leave tangent after the hold"), static_cast<double>(KeyValues[1].Tangent.LeaveTangent), 50.0 * TangentScale, 1.0e-10);
		TestNearlyEqual(TEXT("Tangent at the speed"), static_cast<double>(KeyValues[2].Tangent.LeaveTangent), 200.0 * TangentScale, 1.0e-10);

		for (const FFrameRate& DisplayRate : DisplayRates)
		{
			const int32 NumFrames = FMath::FloorToInt32(5.0 * DisplayRate.AsDecimal());
			double PreviousDistance = 0.0;
			for (int32 FrameIndex = 0; FrameIndex <= NumFrames; ++FrameIndex)
			{
				const FFrameNumber FrameTick = FirstTick + FFrameRate::TransformTime(FFrameTime(FrameIndex), DisplayRate, TickResolution).RoundToFrame();
				const double Time = TickResolution.AsSeconds(FFrameTime(FrameTick - FirstTick));
				float Fraction = -1.0f;
				if (!Channel.Evaluate(FFrameTime(FrameTick), Fraction))
				{
					AddError(TEXT("The rail channel does not evaluate"));
					break;
				}
				const double ExpectedFraction = Profile.GetDistanceAtTime(Time) / TotalDistance;
				if (!FMath::IsNearlyEqual(static_cast<double>(Fraction), ExpectedFraction, FractionTolerance))
				{
					AddError(FString::Printf(TEXT("Frame %d at %.3f fps starting at %d s: the rail is at %.8f of the path and the profile at %.8f"),
						FrameIndex, DisplayRate.AsDecimal(), StartSecond, Fraction, ExpectedFraction));
					break;
				}

				// The distance covered in one frame is the speed of the profile over that frame, within the precision of the rail position.
				const double Distance = static_cast<double>(Fraction) * TotalDistance;
				const double ExpectedStep = Profile.GetDistanceAtTime(Time) - Profile.GetDistanceAtTime(Time - 1.0 / DisplayRate.AsDecimal());
				if (FrameIndex > 0 && !FMath::IsNearlyEqual(Distance - PreviousDistance, ExpectedStep, 2.0 * FractionTolerance * TotalDistance + 0.01))
				{
					AddError(FString::Printf(TEXT("Frame %d at %.3f fps: moved %.5f cm in one frame, the profile moves %.5f cm"),
						FrameIndex, DisplayRate.AsDecimal(), Distance - PreviousDistance, ExpectedStep));
					break;
				}
				PreviousDistance = Distance;
			}
		}
	}

	// The tangents are per tick, so the same profile is keyed at other tick resolutions and read on the frames of three rates.
	const FFrameRate OtherTickResolutions[] = {FFrameRate(1000, 1), FFrameRate(60000, 1), FFrameRate(120000, 1), FFrameRate(240000, 1), FFrameRate(705600, 1)};
	const FFrameRate ReadRates[] = {FFrameRate(24, 1), FFrameRate(30, 1), FFrameRate(60, 1)};
	for (const FFrameRate& OtherTickResolution : OtherTickResolutions)
	{
		const FFrameNumber FirstTick = OtherTickResolution.AsFrameNumber(3.0);
		const FFrameNumber LastTick = FirstTick + OtherTickResolution.AsFrameNumber(5.0);
		FMovieSceneFloatChannel Channel;
		Channel.SetTickResolution(OtherTickResolution);
		if (!TestTrue(TEXT("The rail keys are written at another tick resolution"), Profile.WriteRailKeys(Channel, FirstTick, LastTick, OtherTickResolution))
			|| !TestEqual(TEXT("One key per phase boundary at another tick resolution"), Channel.GetNumKeys(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedKeySeconds))))
		{
			continue;
		}
		for (const FFrameRate& ReadRate : ReadRates)
		{
			const int32 NumFrames = FMath::FloorToInt32(5.0 * ReadRate.AsDecimal());
			for (int32 FrameIndex = 0; FrameIndex <= NumFrames; ++FrameIndex)
			{
				const FFrameNumber FrameTick = FirstTick + FFrameRate::TransformTime(FFrameTime(FrameIndex), ReadRate, OtherTickResolution).RoundToFrame();
				const double ExpectedFraction = Profile.GetDistanceAtTime(OtherTickResolution.AsSeconds(FFrameTime(FrameTick - FirstTick))) / TotalDistance;
				float Fraction = -1.0f;
				Channel.Evaluate(FFrameTime(FrameTick), Fraction);
				if (!FMath::IsNearlyEqual(static_cast<double>(Fraction), ExpectedFraction, FractionTolerance))
				{
					AddError(FString::Printf(TEXT("At %.0f ticks per second, frame %d at %.0f fps: the rail is at %.8f of the path and the profile at %.8f"),
						OtherTickResolution.AsDecimal(), FrameIndex, ReadRate.AsDecimal(), Fraction, ExpectedFraction));
					break;
				}
			}
		}
	}

	// A constant speed has no phase but the one it moves in, so it needs the two end keys only and is a straight line.
	FAnimGenOfflineTrajectorySpeedProfile Constant;
	Constant.Speed = 333.3;
	FSolvedTrajectorySpeedProfile ConstantProfile;
	if (SolveProfile(*this, TEXT("A constant speed"), Constant, ETrajectorySpeedSolve::Distance, 0.0, 5.0, ConstantProfile))
	{
		FMovieSceneFloatChannel Channel;
		const FFrameNumber FirstTick(1000);
		const FFrameNumber LastTick = FirstTick + TickResolution.AsFrameNumber(5.0);
		TestTrue(TEXT("The constant speed keys are written"), ConstantProfile.WriteRailKeys(Channel, FirstTick, LastTick, TickResolution));
		TestEqual(TEXT("A constant speed has two keys"), Channel.GetNumKeys(), 2);
		constexpr int32 NumSamples = 150;
		for (int32 SampleIndex = 0; SampleIndex <= NumSamples; ++SampleIndex)
		{
			const FFrameNumber SampleTick = FirstTick + TickResolution.AsFrameNumber(5.0 * static_cast<double>(SampleIndex) / static_cast<double>(NumSamples));
			const double Alpha = static_cast<double>((SampleTick - FirstTick).Value) / static_cast<double>((LastTick - FirstTick).Value);
			float Fraction = -1.0f;
			Channel.Evaluate(FFrameTime(SampleTick), Fraction);
			if (!FMath::IsNearlyEqual(static_cast<double>(Fraction), Alpha, FractionTolerance))
			{
				AddError(FString::Printf(TEXT("A constant speed is at %.8f of the path after %.8f of the time"), Fraction, Alpha));
				break;
			}
		}
		TestFalse(TEXT("An empty range is not keyed"), ConstantProfile.WriteRailKeys(Channel, FirstTick, FirstTick, TickResolution));
	}
	return true;
}

// 1. Build a new generator and verify the default path: section length kept, walk speed, two points along the facing axis, facing forward.
// 2. Build every direction preset with angle offsets on models that face Y and X, and a world space direction on a rotated path actor, and verify ends and facing.
// 3. Build each of the five modes and verify which value is solved, whether the section is resized, and that snapping ends a resized section on the next whole frame at three rates.
// 4. Build fixed, offset and backward facings and a turn along the path and verify the facing of each point and the extra points of the turn.
// 5. Build ramps by distance that fill a path of a given duration and section length and verify the speed between them.
// 6. Verify the notes about unused or shortened values, that an end facing of ten turns builds 41 points, and that bad angles, direction offsets, distances, start offsets, a path that leaves the allowed area, center facings and an empty section are refused. No cleanup, generators are transient.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineStraightTrajectoryTest, "Animation.AnimGenOffline.Core.Trajectory.Straight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineStraightTrajectoryTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::TrajectoryGenerators;

	FTrajectoryBuildOutput Trajectory;
	FString Error;

	// A new generator walks forward at the walk speed for the length of the section and does not resize it.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		if (TestTrue(TEXT("The defaults build a path"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestFalse(TEXT("The defaults keep the section length"), Trajectory.bResizesSection);
			TestNearlyEqual(TEXT("Default duration"), Trajectory.DurationSeconds, 5.0, ExactTolerance);
			TestNearlyEqual(TEXT("Default path length"), Trajectory.PathLength, WalkSpeed * 5.0, ExactTolerance);
			TestEqual(TEXT("A straight path has two points"), Trajectory.SplinePoints.Num(), 2);
			TestTrue(TEXT("The default path starts at the path actor"), Trajectory.SplinePoints[0].GetLocation().Equals(FVector::ZeroVector, ExactTolerance));
			TestTrue(TEXT("The default path runs along the facing axis"),
				Trajectory.SplinePoints[1].GetLocation().Equals(FVector(0.0, WalkSpeed * 5.0, 0.0), 1.0e-4));
			TestTrue(TEXT("The default path keeps facing forward"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 90.0), 90.0));
			TestNearlyEqual(TEXT("The default speed is constant"), Trajectory.SpeedProfile.GetSpeedAtTime(2.5), WalkSpeed, ExactTolerance);
		}
	}

	// Directions: clockwise from forward seen from above, for a model that faces along Y and one that faces along X.
	struct FDirectionCase
	{
		EAnimGenOfflineTrajectoryDirection Direction;
		double AngleOffset;
		double ExpectedAngle;
	};
	const FDirectionCase DirectionCases[] = {
		{EAnimGenOfflineTrajectoryDirection::Forward, 0.0, 0.0},
		{EAnimGenOfflineTrajectoryDirection::ForwardRight, 0.0, 45.0},
		{EAnimGenOfflineTrajectoryDirection::Right, 0.0, 90.0},
		{EAnimGenOfflineTrajectoryDirection::BackwardRight, 0.0, 135.0},
		{EAnimGenOfflineTrajectoryDirection::Backward, 0.0, 180.0},
		{EAnimGenOfflineTrajectoryDirection::BackwardLeft, 0.0, -135.0},
		{EAnimGenOfflineTrajectoryDirection::Left, 0.0, -90.0},
		{EAnimGenOfflineTrajectoryDirection::ForwardLeft, 0.0, -45.0},
		{EAnimGenOfflineTrajectoryDirection::Forward, 30.0, 30.0},
		{EAnimGenOfflineTrajectoryDirection::Left, -20.0, -110.0}
	};
	const double FacingAxisYaws[] = {90.0, 0.0};
	for (const double FacingAxisYaw : FacingAxisYaws)
	{
		for (const FDirectionCase& DirectionCase : DirectionCases)
		{
			const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
			Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
			Generator->SetDistance(400.0);
			Generator->SetDirection(DirectionCase.Direction, Generator->GetDirectionAngleOffset(), Generator->GetDirectionSpace());
			Generator->SetDirection(Generator->GetDirection(), DirectionCase.AngleOffset, Generator->GetDirectionSpace());
			Generator->SetStartOffset(FVector(10.0, -20.0, 30.0));
			Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::AlongPath);
			if (!TestTrue(TEXT("A direction builds a path"), Generator->BuildTrajectory(MakeBuildInput(5.0, FacingAxisYaw), Trajectory, Error)))
			{
				continue;
			}
			const double TravelRadians = FMath::DegreesToRadians(FacingAxisYaw + DirectionCase.ExpectedAngle);
			const FVector ExpectedEnd = FVector(10.0, -20.0, 30.0) + FVector(FMath::Cos(TravelRadians), FMath::Sin(TravelRadians), 0.0) * 400.0;
			const bool bEndsRight = Trajectory.SplinePoints.Last().GetLocation().Equals(ExpectedEnd, 1.0e-6)
				&& Trajectory.SplinePoints[0].GetLocation().Equals(FVector(10.0, -20.0, 30.0), 1.0e-6);
			if (!bEndsRight)
			{
				AddError(FString::Printf(TEXT("Direction %d with offset %.0f on facing axis yaw %.0f ends at %s, expected %s"),
					static_cast<int32>(DirectionCase.Direction), DirectionCase.AngleOffset, FacingAxisYaw,
					*Trajectory.SplinePoints.Last().GetLocation().ToString(), *ExpectedEnd.ToString()));
			}
			TestNearlyEqual(TEXT("The path has the given length"), FVector::Dist(Trajectory.SplinePoints[0].GetLocation(), Trajectory.SplinePoints.Last().GetLocation()), 400.0, 1.0e-6);
			TestTrue(TEXT("Facing along the path faces the direction of travel"),
				IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], FacingAxisYaw), FacingAxisYaw + DirectionCase.ExpectedAngle));
		}
	}

	// A world space direction is a world yaw, whatever the path actor is rotated to and whatever axis the model faces.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(100.0);
		Generator->SetDirection(Generator->GetDirection(), Generator->GetDirectionAngleOffset(), EAnimGenOfflineTrajectorySpace::World);
		Generator->SetDirection(EAnimGenOfflineTrajectoryDirection::Right, Generator->GetDirectionAngleOffset(), Generator->GetDirectionSpace());
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::World, Generator->GetFacingAngle());
		Generator->SetFacing(Generator->GetFacing(), 10.0);
		if (TestTrue(TEXT("A world direction builds a path"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0, 30.0), Trajectory, Error)))
		{
			// World Y seen from a path actor that is turned 30 degrees is 60 degrees from its X axis.
			const FVector ExpectedEnd(100.0 * FMath::Cos(FMath::DegreesToRadians(60.0)), 100.0 * FMath::Sin(FMath::DegreesToRadians(60.0)), 0.0);
			TestTrue(TEXT("World right is world Y"), Trajectory.SplinePoints.Last().GetLocation().Equals(ExpectedEnd, 1.0e-6));
			TestTrue(TEXT("A world facing is a world yaw"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 0.0) + 30.0, 10.0));
		}
	}

	// Modes: the two given values decide the third.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->GetSpeedProfile().Speed = 200.0;
		Generator->SetDistance(700.0);
		Generator->SetDuration(2.5);

		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		if (TestTrue(TEXT("Speed and distance build a path"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("Speed and distance resize the section"), Trajectory.bResizesSection);
			TestNearlyEqual(TEXT("Speed and distance give the duration"), Trajectory.DurationSeconds, 3.5, ExactTolerance);
			TestNearlyEqual(TEXT("Speed and distance keep the distance"), Trajectory.PathLength, 700.0, ExactTolerance);
		}
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Duration);
		if (TestTrue(TEXT("Speed and duration build a path"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("Speed and duration resize the section"), Trajectory.bResizesSection);
			TestNearlyEqual(TEXT("Speed and duration keep the duration"), Trajectory.DurationSeconds, 2.5, ExactTolerance);
			TestNearlyEqual(TEXT("Speed and duration give the distance"), Trajectory.PathLength, 500.0, ExactTolerance);
		}
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::SectionLength);
		if (TestTrue(TEXT("Speed and section length build a path"), Generator->BuildTrajectory(MakeBuildInput(4.0), Trajectory, Error)))
		{
			TestFalse(TEXT("Speed and section length keep the section"), Trajectory.bResizesSection);
			TestNearlyEqual(TEXT("Speed and section length give the distance"), Trajectory.PathLength, 800.0, ExactTolerance);
		}
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndDuration);
		if (TestTrue(TEXT("Distance and duration build a path"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("Distance and duration resize the section"), Trajectory.bResizesSection);
			TestNearlyEqual(TEXT("Distance and duration give the speed"), Trajectory.SpeedProfile.GetSpeedAtTime(1.0), 280.0, ExactTolerance);
			TestNearlyEqual(TEXT("Distance and duration keep the distance"), Trajectory.PathLength, 700.0, ExactTolerance);
		}
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength);
		if (TestTrue(TEXT("Distance and section length build a path"), Generator->BuildTrajectory(MakeBuildInput(7.0), Trajectory, Error)))
		{
			TestFalse(TEXT("Distance and section length keep the section"), Trajectory.bResizesSection);
			TestNearlyEqual(TEXT("Distance and section length give the speed"), Trajectory.SpeedProfile.GetSpeedAtTime(1.0), 100.0, ExactTolerance);
			TestNearlyEqual(TEXT("Distance and section length keep the duration"), Trajectory.DurationSeconds, 7.0, ExactTolerance);
		}

		// A resized section ends on the next whole frame, and the character stands for the part of a frame that adds.
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(1000.0);
		Generator->GetSpeedProfile().Speed = 140.0;
		const FFrameRate DisplayRates[] = {FFrameRate(24, 1), FFrameRate(30, 1), FFrameRate(60, 1)};
		for (const FFrameRate& DisplayRate : DisplayRates)
		{
			FTrajectoryBuildInput Input = MakeBuildInput(5.0);
			Input.DisplayRate = DisplayRate;
			if (!TestTrue(TEXT("A path that ends between frames builds"), Generator->BuildTrajectory(Input, Trajectory, Error)))
			{
				continue;
			}
			const double NumFrames = Trajectory.DurationSeconds * DisplayRate.AsDecimal();
			const double MoveDuration = 1000.0 / 140.0;
			TestNearlyEqual(TEXT("The section ends on a whole frame"), NumFrames, FMath::RoundToDouble(NumFrames), 1.0e-6);
			TestTrue(TEXT("The section ends on the first frame after the path"),
				Trajectory.DurationSeconds >= MoveDuration && Trajectory.DurationSeconds < MoveDuration + 1.0 / DisplayRate.AsDecimal());
			TestNearlyEqual(TEXT("Snapping keeps the distance"), Trajectory.SpeedProfile.GetDistance(), 1000.0, ExactTolerance);
			TestNearlyEqual(TEXT("Snapping keeps the speed"), Trajectory.SpeedProfile.GetSpeedAtTime(MoveDuration * 0.99), 140.0, ExactTolerance);
			TestNearlyEqual(TEXT("The character arrives when the speed says so"), Trajectory.SpeedProfile.GetDistanceAtTime(MoveDuration), 1000.0, ExactTolerance);
		}
		Generator->SetSnapToFrames(false);
		if (TestTrue(TEXT("A path without snapping builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Without snapping the section ends with the path"), Trajectory.DurationSeconds, 1000.0 / 140.0, ExactTolerance);
		}
	}

	// Facing: a fixed facing strafes, an offset along the path walks backward, a turn spreads over the distance.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(300.0);
		Generator->SetDirection(EAnimGenOfflineTrajectoryDirection::Right, Generator->GetDirectionAngleOffset(), Generator->GetDirectionSpace());
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::Character, Generator->GetFacingAngle());
		if (TestTrue(TEXT("A strafe builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("A fixed facing keeps facing forward while the path goes right"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 90.0), 90.0)
				&& IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 90.0), 90.0));
			TestTrue(TEXT("The strafe goes to the right of a model that faces Y"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector(-300.0, 0.0, 0.0), 1.0e-6));
		}
		Generator->SetFacing(Generator->GetFacing(), 25.0);
		if (TestTrue(TEXT("A fixed facing angle builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("A fixed facing angle turns the character clockwise"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 90.0), 115.0));
		}
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::AlongPath, Generator->GetFacingAngle());
		Generator->SetFacing(Generator->GetFacing(), 180.0);
		if (TestTrue(TEXT("Walking backward builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("A facing angle of 180 along the path faces away from the travel"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 90.0), 0.0));
		}
		Generator->SetFacing(Generator->GetFacing(), -30.0);
		Generator->SetTurnAlongPath(true, Generator->GetEndFacingAngle());
		Generator->SetTurnAlongPath(Generator->GetTurnAlongPath(), 240.0);
		if (TestTrue(TEXT("A turn along the path builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			// The turn of 270 degrees is split into three steps of 90, each short enough for the spline to turn the right way.
			if (TestEqual(TEXT("A turn adds spline points"), Trajectory.SplinePoints.Num(), 4))
			{
				for (int32 PointIndex = 0; PointIndex < Trajectory.SplinePoints.Num(); ++PointIndex)
				{
					const double PathAlpha = static_cast<double>(PointIndex) / 3.0;
					TestTrue(TEXT("The facing turns evenly over the distance"),
						IsYawNear(GetFacingYaw(Trajectory.SplinePoints[PointIndex], 90.0), 180.0 + FMath::Lerp(-30.0, 240.0, PathAlpha)));
					TestTrue(TEXT("The points of a turn are evenly spaced"),
						Trajectory.SplinePoints[PointIndex].GetLocation().Equals(FVector(-300.0 * PathAlpha, 0.0, 0.0), 1.0e-6));
				}
			}
		}
	}

	// With the defaults the character keeps looking forward, so the direction presets strafe and Backward walks backward.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		TestTrue(TEXT("A new straight path has a fixed facing"), Generator->GetFacing() == EAnimGenOfflineTrajectoryFacing::Character);
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(300.0);
		Generator->SetDirection(EAnimGenOfflineTrajectoryDirection::Backward);
		if (TestTrue(TEXT("Walking backward with the defaults builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("Backward moves against the facing axis"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector(0.0, -300.0, 0.0), 1.0e-6));
			TestTrue(TEXT("Backward keeps the character looking forward"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 90.0), 90.0)
				&& IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 90.0), 90.0));
		}
		Generator->SetDirection(EAnimGenOfflineTrajectoryDirection::Left);
		if (TestTrue(TEXT("A strafe to the left with the defaults builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("Left moves to the left of a model that faces Y"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector(300.0, 0.0, 0.0), 1.0e-6));
			TestTrue(TEXT("Left keeps the character looking forward"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 90.0), 90.0));
		}
	}

	// A distance and a duration with ramps by distance that fill the path: 500 cm in 5 seconds peaks at 200 cm/s in the middle.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndDuration);
		Generator->SetDistance(500.0);
		Generator->SetDuration(5.0);
		Generator->GetSpeedProfile().RampUnit = EAnimGenOfflineTrajectoryRampUnit::Distance;
		Generator->GetSpeedProfile().AccelerationDistance = 250.0;
		Generator->GetSpeedProfile().DecelerationDistance = 250.0;
		if (TestTrue(TEXT("Ramps that fill a path of a given duration build"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("The speed between ramps that fill the path"), Trajectory.SpeedProfile.GetSpeedAtTime(2.5, false), 200.0, 1.0e-5);
			TestNearlyEqual(TEXT("Ramps that fill the path keep its duration"), Trajectory.DurationSeconds, 5.0, 1.0e-5);
		}
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength);
		if (TestTrue(TEXT("Ramps that fill a path in the section length build"), Generator->BuildTrajectory(MakeBuildInput(10.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("The speed between ramps that fill the section"), Trajectory.SpeedProfile.GetSpeedAtTime(5.0, false), 100.0, 1.0e-5);
		}
	}

	// A value that is set and not used is named in the notes of the path. A path that uses every value has no notes.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		TestTrue(TEXT("The defaults build without notes"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error) && Trajectory.Notes.IsEmpty());
		Generator->GetSpeedProfile().StartSpeed = 50.0;
		TestTrue(TEXT("A start speed without a speed up is named"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)
			&& Trajectory.Notes.Num() == 1 && Trajectory.Notes[0].Contains(TEXT("StartSpeed")));
		Generator->GetSpeedProfile().StartSpeed = 0.0;
		Generator->GetSpeedProfile().EndSpeed = 50.0;
		TestTrue(TEXT("An end speed without a slow down is named"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)
			&& Trajectory.Notes.Num() == 1 && Trajectory.Notes[0].Contains(TEXT("EndSpeed")));
		Generator->GetSpeedProfile().EndSpeed = 0.0;
		Generator->GetSpeedProfile().AccelerationDistance = 100.0;
		TestTrue(TEXT("A ramp distance while the ramps are times is named"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)
			&& Trajectory.Notes.Num() == 1 && Trajectory.Notes[0].Contains(TEXT("AccelerationDistance")));
		TestNearlyEqual(TEXT("A ramp distance while the ramps are times makes no ramp"), Trajectory.SpeedProfile.GetSpeedAtTime(0.0), WalkSpeed, ExactTolerance);
		Generator->GetSpeedProfile().RampUnit = EAnimGenOfflineTrajectoryRampUnit::Distance;
		Generator->GetSpeedProfile().DecelerationDuration = 1.0;
		TestTrue(TEXT("A ramp time while the ramps are distances is named"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)
			&& Trajectory.Notes.Num() == 1 && Trajectory.Notes[0].Contains(TEXT("DecelerationDuration")));
		Generator->GetSpeedProfile() = FAnimGenOfflineTrajectorySpeedProfile();
		Generator->GetSpeedProfile().AccelerationDuration = 4.0;
		Generator->GetSpeedProfile().DecelerationDuration = 4.0;
		TestTrue(TEXT("Shortened ramps are named"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)
			&& Trajectory.Notes.Num() == 1 && Trajectory.Notes[0].Contains(TEXT("shortened")));
	}

	// Angles beyond the ranges of the details panel and a path that leaves the area a path may cover are refused.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(100.0);
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::Character, 720.0);
		TestFalse(TEXT("A facing angle beyond a full turn is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::Character, 0.0);
		Generator->SetTurnAlongPath(true, 1.0e9);
		TestFalse(TEXT("An end facing angle beyond ten turns is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetTurnAlongPath(true, 3600.0);
		TestTrue(TEXT("An end facing angle of ten turns builds with a point per quarter turn"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)
			&& Trajectory.SplinePoints.Num() == 41);
		Generator->SetTurnAlongPath(false, 0.0);
		Generator->SetDirection(EAnimGenOfflineTrajectoryDirection::Forward, 400.0);
		TestFalse(TEXT("A direction offset beyond a full turn is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetDirection(EAnimGenOfflineTrajectoryDirection::Forward);
		Generator->SetStartOffset(FVector(0.0, MaxTrajectoryCoordinate - 50.0, 0.0));
		TestFalse(TEXT("A path that ends beyond the area a path may cover is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		TestTrue(TEXT("A path that leaves the area gives a reason and no points"), !Error.IsEmpty() && Trajectory.SplinePoints.IsEmpty());
		Generator->SetStartOffset(FVector(0.0, MaxTrajectoryCoordinate - 150.0, 0.0));
		TestTrue(TEXT("A path that ends inside the area builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
	}


	// Values that cannot make a path are refused with a reason and give no points.
	{
		const double NotANumber = FMath::Sqrt(-1.0);
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		Generator->SetDistance(0.0);
		TestFalse(TEXT("A distance of zero is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		TestFalse(TEXT("A refused distance gives a reason"), Error.IsEmpty());
		Generator->SetDistance(-50.0);
		TestFalse(TEXT("A negative distance is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetDistance(NotANumber);
		TestFalse(TEXT("A distance that is not a number is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetDistance(MaxTrajectoryPathLength * 10.0);
		TestFalse(TEXT("A distance beyond the limit is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetDistance(100.0);
		Generator->SetFacing(Generator->GetFacing(), NotANumber);
		TestFalse(TEXT("A facing angle that is not a number is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetFacing(Generator->GetFacing(), 0.0);
		Generator->SetStartOffset(FVector(MaxTrajectoryCoordinate * 10.0, 0.0, 0.0));
		TestFalse(TEXT("A start offset beyond the limit is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetStartOffset(FVector::ZeroVector);
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::TowardCenter, Generator->GetFacingAngle());
		TestFalse(TEXT("A straight path has no center to face"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		TestTrue(TEXT("The details panel leaves the center facings out for a straight path"), Generator->GetRestrictedFacingValues().Num() == 2);
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::AlongPath, Generator->GetFacingAngle());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::SectionLength);
		TestFalse(TEXT("A section without a length is refused"), Generator->BuildTrajectory(MakeBuildInput(0.0), Trajectory, Error));
		TestTrue(TEXT("A refused path has no points"), Trajectory.SplinePoints.IsEmpty());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
		TestTrue(TEXT("The generator builds again after valid values"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
	}
	return true;
}

// 1. Build a new generator and verify one clockwise lap of 2 m radius from the path actor, a duration on a whole frame and every point on the circle.
// 2. Build part arcs and several laps for both turn directions and placements and verify start, end, end facing, equal chords and the path error.
// 3. Build ten fine laps and the most laps and verify all 2048 pieces, the note with the error, a widest piece of 15 degrees and the refusals beyond the laps.
// 4. Verify a smaller allowed error uses more points, and each facing mode with center facings and a turn along the circle.
// 5. Build from speed and section length and from distance and section length, then verify a bad radius, arc angle and path error are refused. No cleanup, generators are transient.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCircularTrajectoryTest, "Animation.AnimGenOffline.Core.Trajectory.Circular",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCircularTrajectoryTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::TrajectoryGenerators;

	FTrajectoryBuildOutput Trajectory;
	FString Error;

	// A new generator walks one lap of 2 m radius to the right, starting at the path actor and facing along the path.
	{
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		if (TestTrue(TEXT("The defaults build a circle"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			const double Circumference = UE_DOUBLE_TWO_PI * 200.0;
			TestNearlyEqual(TEXT("Default arc length"), Trajectory.PathLength, Circumference, ExactTolerance);
			TestTrue(TEXT("The default circle resizes the section"), Trajectory.bResizesSection);
			TestTrue(TEXT("The default circle takes the lap time and ends on a frame"),
				Trajectory.DurationSeconds >= Circumference / WalkSpeed && Trajectory.DurationSeconds < Circumference / WalkSpeed + 1.0 / 30.0);
			TestTrue(TEXT("The default circle starts at the path actor"), Trajectory.SplinePoints[0].GetLocation().Equals(FVector::ZeroVector, 1.0e-6));
			TestTrue(TEXT("One lap ends where it starts"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector::ZeroVector, 1.0e-6));
			TestTrue(TEXT("The default circle starts forward"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 90.0), 90.0));

			// A model that faces Y has its right at negative X, so the center of a clockwise circle is there.
			const FVector Center(-200.0, 0.0, 0.0);
			for (const FTransform& SplinePoint : Trajectory.SplinePoints)
			{
				if (!FMath::IsNearlyEqual(FVector::Dist(SplinePoint.GetLocation(), Center), 200.0, 1.0e-6))
				{
					AddError(FString::Printf(TEXT("The point %s is not on the default circle"), *SplinePoint.GetLocation().ToString()));
					break;
				}
			}
		}
	}

	// Turn directions, placements, part arcs and several laps, on a circle of 300 cm that starts along X for a model that faces X.
	struct FArcCase
	{
		EAnimGenOfflineTrajectoryTurn Turn;
		EAnimGenOfflineTrajectoryCirclePlacement Placement;
		double ArcAngle;
	};
	const FArcCase ArcCases[] = {
		{EAnimGenOfflineTrajectoryTurn::Clockwise, EAnimGenOfflineTrajectoryCirclePlacement::StartAtPathActor, 90.0},
		{EAnimGenOfflineTrajectoryTurn::CounterClockwise, EAnimGenOfflineTrajectoryCirclePlacement::StartAtPathActor, 90.0},
		{EAnimGenOfflineTrajectoryTurn::Clockwise, EAnimGenOfflineTrajectoryCirclePlacement::CenterAtPathActor, 180.0},
		{EAnimGenOfflineTrajectoryTurn::CounterClockwise, EAnimGenOfflineTrajectoryCirclePlacement::CenterAtPathActor, 45.0},
		{EAnimGenOfflineTrajectoryTurn::Clockwise, EAnimGenOfflineTrajectoryCirclePlacement::StartAtPathActor, 900.0},
		{EAnimGenOfflineTrajectoryTurn::CounterClockwise, EAnimGenOfflineTrajectoryCirclePlacement::StartAtPathActor, 725.0}
	};
	for (const FArcCase& ArcCase : ArcCases)
	{
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		Generator->SetRadius(300.0);
		Generator->SetArcAngle(ArcCase.ArcAngle);
		Generator->SetTurnDirection(ArcCase.Turn);
		Generator->SetPlacement(ArcCase.Placement);
		Generator->SetStartOffset(FVector(50.0, 60.0, 7.0));
		if (!TestTrue(TEXT("An arc builds"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0), Trajectory, Error)))
		{
			continue;
		}

		// The path starts along X. Yaw grows clockwise seen from above, so a clockwise circle has its center toward Y.
		const double TurnSign = ArcCase.Turn == EAnimGenOfflineTrajectoryTurn::Clockwise ? 1.0 : -1.0;
		const FVector StartToCenter(0.0, TurnSign * 300.0, 0.0);
		const bool bCentered = ArcCase.Placement == EAnimGenOfflineTrajectoryCirclePlacement::CenterAtPathActor;
		const FVector Center = FVector(50.0, 60.0, 7.0) + (bCentered ? FVector::ZeroVector : StartToCenter);
		const FVector ExpectedStart = Center - StartToCenter;
		const double EndRadians = FMath::DegreesToRadians(TurnSign * (ArcCase.ArcAngle - 90.0));
		const FVector ExpectedEnd = Center + FVector(FMath::Cos(EndRadians), FMath::Sin(EndRadians), 0.0) * 300.0;
		const int32 NumPoints = Trajectory.SplinePoints.Num();
		TestNearlyEqual(TEXT("Arc length"), Trajectory.PathLength, 300.0 * FMath::DegreesToRadians(ArcCase.ArcAngle), 1.0e-6);
		TestTrue(TEXT("The arc starts where its placement puts it"), Trajectory.SplinePoints[0].GetLocation().Equals(ExpectedStart, 1.0e-6));
		if (!Trajectory.SplinePoints.Last().GetLocation().Equals(ExpectedEnd, 1.0e-6))
		{
			AddError(FString::Printf(TEXT("An arc of %.0f degrees ends at %s, expected %s"), ArcCase.ArcAngle,
				*Trajectory.SplinePoints.Last().GetLocation().ToString(), *ExpectedEnd.ToString()));
		}
		TestTrue(TEXT("The arc starts along its start direction"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 0.0), 0.0));
		TestTrue(TEXT("The arc ends turned by its angle"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 0.0), TurnSign * ArcCase.ArcAngle));

		// Every point is on the circle, the pieces are equally long, and no piece leaves the circle by more than the allowed error.
		const double StepRadians = FMath::DegreesToRadians(ArcCase.ArcAngle) / static_cast<double>(NumPoints - 1);
		const double ExpectedChord = 2.0 * 300.0 * FMath::Sin(StepRadians * 0.5);
		bool bShapeIsRight = 300.0 * (1.0 - FMath::Cos(StepRadians * 0.5)) <= Generator->GetMaxPathError() + 1.0e-9;
		for (int32 PointIndex = 0; PointIndex < NumPoints && bShapeIsRight; ++PointIndex)
		{
			const FVector Location = Trajectory.SplinePoints[PointIndex].GetLocation();
			bShapeIsRight = FMath::IsNearlyEqual(FVector::Dist(Location, Center), 300.0, 1.0e-6)
				&& (PointIndex == 0 || FMath::IsNearlyEqual(FVector::Dist(Location, Trajectory.SplinePoints[PointIndex - 1].GetLocation()), ExpectedChord, 1.0e-6));
		}
		TestTrue(TEXT("The points lie on the circle, evenly spaced and within the allowed error"), bShapeIsRight);
	}

	// A path of many laps runs out of pieces. It is still built with its points on the circle, a note says how far it leaves the
	// circle, and a path that turns further than the pieces can follow is refused.
	{
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		Generator->SetMaxPathError(0.001);
		TestTrue(TEXT("One fine lap builds without notes"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error) && Trajectory.Notes.IsEmpty());
		Generator->SetArcAngle(3600.0);
		if (TestTrue(TEXT("Ten fine laps build"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			// 2048 pieces over ten laps span 1.76 degrees each, which leaves a circle of 200 cm radius by 0.024 cm.
			TestEqual(TEXT("Ten fine laps use every piece a path may have"), Trajectory.SplinePoints.Num(), 2049);
			TestTrue(TEXT("The note gives the distance the path leaves the circle by"), Trajectory.Notes.Num() == 1 && Trajectory.Notes[0].Contains(TEXT("0.024")));
			TestTrue(TEXT("Ten laps end where they start"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector::ZeroVector, 1.0e-5));
		}
		Generator->SetRadius(4.0);
		Generator->SetArcAngle(UAnimGenOfflineCircularTrajectoryGenerator::GetMaxArcAngle());
		if (TestTrue(TEXT("The most laps a path may have build"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			// The widest piece is 15 degrees, far below the half turn at which the spline would turn the character the wrong way around.
			const double StepYaw = FMath::FindDeltaAngleDegrees(GetFacingYaw(Trajectory.SplinePoints[0], 90.0), GetFacingYaw(Trajectory.SplinePoints[1], 90.0));
			TestNearlyEqual(TEXT("The widest piece of a circle"), StepYaw, 15.0, 1.0e-6);
			TestEqual(TEXT("The most laps use every piece"), Trajectory.SplinePoints.Num(), 2049);
		}
		Generator->SetArcAngle(UAnimGenOfflineCircularTrajectoryGenerator::GetMaxArcAngle() + 360.0);
		TestFalse(TEXT("More laps than the pieces can follow are refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		TestTrue(TEXT("The refusal names the laps"), Error.Contains(TEXT("laps")));
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::SectionLength);
		Generator->SetRadius(1.0);
		Generator->GetSpeedProfile().Speed = 200.0;
		TestFalse(TEXT("A speed and a section that turn further than the pieces can follow are refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		TestTrue(TEXT("That refusal names the laps too"), Error.Contains(TEXT("laps")));
	}


	// A smaller allowed error uses more points.
	{
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		Generator->SetMaxPathError(1.0);
		TestTrue(TEXT("A coarse circle builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		const int32 NumCoarsePoints = Trajectory.SplinePoints.Num();
		Generator->SetMaxPathError(0.01);
		TestTrue(TEXT("A fine circle builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		TestTrue(TEXT("A smaller allowed error uses more points"), Trajectory.SplinePoints.Num() > NumCoarsePoints * 5);
	}

	// Facing: the center is a quarter turn to the side the path turns to.
	{
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		Generator->SetArcAngle(90.0);
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::TowardCenter, Generator->GetFacingAngle());
		TestTrue(TEXT("A circle has a center to face"), Generator->GetRestrictedFacingValues().IsEmpty());
		if (TestTrue(TEXT("Facing the center builds"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0), Trajectory, Error)))
		{
			TestTrue(TEXT("Facing the center of a clockwise circle faces right of the travel at the start"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 0.0), 90.0));
			TestTrue(TEXT("Facing the center of a clockwise circle faces right of the travel at the end"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 0.0), 180.0));
			for (const FTransform& SplinePoint : Trajectory.SplinePoints)
			{
				const FVector ToCenter = FVector(0.0, 200.0, 0.0) - SplinePoint.GetLocation();
				const double CenterYaw = FMath::RadiansToDegrees(FMath::Atan2(ToCenter.Y, ToCenter.X));
				if (!IsYawNear(GetFacingYaw(SplinePoint, 0.0), CenterYaw))
				{
					AddError(TEXT("A point of the circle does not face its center"));
					break;
				}
			}
		}
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::AwayFromCenter, Generator->GetFacingAngle());
		Generator->SetTurnDirection(EAnimGenOfflineTrajectoryTurn::CounterClockwise);
		if (TestTrue(TEXT("Facing away from the center builds"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0), Trajectory, Error)))
		{
			TestTrue(TEXT("Facing away from the center of a counterclockwise circle faces right of the travel"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 0.0), 90.0));
		}
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::Character, Generator->GetFacingAngle());
		Generator->SetFacing(Generator->GetFacing(), 40.0);
		if (TestTrue(TEXT("A fixed facing on a circle builds"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0), Trajectory, Error)))
		{
			TestTrue(TEXT("A fixed facing does not turn with the circle"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 0.0), 40.0)
				&& IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 0.0), 40.0));
		}
		Generator->SetFacing(EAnimGenOfflineTrajectoryFacing::AlongPath, Generator->GetFacingAngle());
		Generator->SetFacing(Generator->GetFacing(), 0.0);
		Generator->SetTurnAlongPath(true, Generator->GetEndFacingAngle());
		Generator->SetTurnAlongPath(Generator->GetTurnAlongPath(), 180.0);
		if (TestTrue(TEXT("A turn on a circle builds"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0), Trajectory, Error)))
		{
			TestTrue(TEXT("The turn adds to the turn of the circle"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 0.0), -90.0 + 180.0));
		}
	}

	// Speed and section length decide the arc: 5 seconds at 200 cm/s on a radius of 100 cm is 10 radians.
	{
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::SectionLength);
		Generator->SetRadius(100.0);
		Generator->GetSpeedProfile().Speed = 200.0;
		if (TestTrue(TEXT("A circle from speed and section length builds"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Arc length from speed and section length"), Trajectory.PathLength, 1000.0, ExactTolerance);
			TestTrue(TEXT("The arc turns by its length over the radius"),
				IsYawNear(GetFacingYaw(Trajectory.SplinePoints.Last(), 0.0), FMath::RadiansToDegrees(10.0)));
		}
		Generator->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndSectionLength);
		Generator->SetArcAngle(360.0);
		if (TestTrue(TEXT("A lap in the section length builds"), Generator->BuildTrajectory(MakeBuildInput(4.0, 0.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("The speed that fits one lap into the section"), Trajectory.SpeedProfile.GetSpeedAtTime(1.0), UE_DOUBLE_TWO_PI * 100.0 / 4.0, ExactTolerance);
		}

		const double NotANumber = FMath::Sqrt(-1.0);
		Generator->SetRadius(0.0);
		TestFalse(TEXT("A radius of zero is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		TestFalse(TEXT("A refused radius gives a reason"), Error.IsEmpty());
		Generator->SetRadius(NotANumber);
		TestFalse(TEXT("A radius that is not a number is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetRadius(100.0);
		Generator->SetArcAngle(-90.0);
		TestFalse(TEXT("A negative arc angle is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetArcAngle(1.0e9);
		TestFalse(TEXT("An arc beyond the length limit is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
		Generator->SetArcAngle(360.0);
		Generator->SetMaxPathError(0.0);
		TestFalse(TEXT("An allowed error of zero is refused"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error));
	}
	return true;
}

// 1. Write straight legacy data for a constant speed, the defaults, a duration with a constant part and a strafe, and distances with a slow down, and load it as older data.
// 2. Verify the converted mode, facing and speed profile build the duration, distance, speeds and points the legacy values describe.
// 3. Load legacy circles with defaults and with other values and verify placement, speed in cm/s, points, fixed rotation and a fine path error.
// 4. Load every combination of legacy mode, start speed, target speed and transition point and verify each path or its refusal.
// 5. Verify a legacy circle on a model that faces X starts a quarter turn from one that faces Y, and that current data loads unchanged. No cleanup, objects are transient.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryLegacyDataTest, "Animation.AnimGenOffline.Core.Trajectory.LegacyData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryLegacyDataTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::TrajectoryGenerators;

	FTrajectoryBuildOutput Trajectory;
	FString Error;

	// A constant 100 cm/s over 300 cm, saved as a start and a target speed of 100 with a transition point of zero.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyStraightTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyStraightTrajectoryData>());
		Legacy->Mode = EAnimGenOfflineTrajectoryMode::Distance;
		Legacy->Distance = 300.0;
		Legacy->StartSpeed = 100.0;
		Legacy->TargetSpeed = 100.0;
		Legacy->TransitionPoint = 0.0;
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		TestTrue(TEXT("The distance mode is kept"), Generator->GetMode() == EAnimGenOfflineTrajectoryMode::Distance);
		TestNearlyEqual(TEXT("The distance is kept"), Generator->GetDistance(), 300.0, ExactTolerance);
		TestTrue(TEXT("A saved straight path keeps its rotation"), Generator->GetFacing() == EAnimGenOfflineTrajectoryFacing::Character);
		if (TestTrue(TEXT("The saved constant speed builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Saved constant speed duration"), Trajectory.DurationSeconds, 3.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved constant speed at the start"), Trajectory.SpeedProfile.GetSpeedAtTime(0.0), 100.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved constant speed in the middle"), Trajectory.SpeedProfile.GetSpeedAtTime(1.5), 100.0, ExactTolerance);
			TestTrue(TEXT("The saved path runs forward"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector(0.0, 300.0, 0.0), 1.0e-6));
		}
	}

	// Nothing but defaults was saved: 3 seconds from standing still to the walk speed. The saved transition point of 50 percent
	// has no meaning with a start speed of zero and is read as zero.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyStraightTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyStraightTrajectoryData>());
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		TestTrue(TEXT("The saved default mode is the duration"), Generator->GetMode() == EAnimGenOfflineTrajectoryMode::Duration);
		if (TestTrue(TEXT("The saved defaults build"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Saved default duration"), Trajectory.DurationSeconds, 3.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved default distance"), Trajectory.PathLength, 0.5 * WalkSpeed * 3.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved default speed halfway"), Trajectory.SpeedProfile.GetSpeedAtTime(1.5), 0.5 * WalkSpeed, ExactTolerance);
		}
	}

	// A duration with a constant part: 1 second at 100 cm/s, then 3 seconds from 100 to 300 cm/s, strafing left with a rotation.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyStraightTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyStraightTrajectoryData>());
		Legacy->Duration = 4.0;
		Legacy->StartSpeed = 100.0;
		Legacy->TargetSpeed = 300.0;
		Legacy->TransitionPoint = 25.0;
		Legacy->Direction = EAnimGenOfflineTrajectoryDirection::Left;
		Legacy->ActorRotationOffset = 45.0;
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		if (TestTrue(TEXT("The saved duration path builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Saved duration"), Trajectory.DurationSeconds, 4.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved distance"), Trajectory.PathLength, 100.0 + 600.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved speed in the constant part"), Trajectory.SpeedProfile.GetSpeedAtTime(0.5), 100.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved speed halfway the change"), Trajectory.SpeedProfile.GetSpeedAtTime(2.5), 200.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved speed at the end"), Trajectory.SpeedProfile.GetSpeedAtTime(4.0, false), 300.0, ExactTolerance);
			TestTrue(TEXT("Saved left is positive X for a model that faces Y"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector(700.0, 0.0, 0.0), 1.0e-6));
			TestNearlyEqual(TEXT("The saved rotation is the actor yaw"), FRotator::NormalizeAxis(Trajectory.SplinePoints[0].Rotator().Yaw), 45.0, 1.0e-4);
		}
	}

	// A distance with a constant part: 500 cm at 200 cm/s, then 500 cm slowing down to a stop, which takes 2.5 and 5 seconds.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyStraightTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyStraightTrajectoryData>());
		Legacy->Mode = EAnimGenOfflineTrajectoryMode::Distance;
		Legacy->Distance = 1000.0;
		Legacy->StartSpeed = 200.0;
		Legacy->TargetSpeed = 0.0;
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		if (TestTrue(TEXT("The saved distance path builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Saved distance path duration"), Trajectory.DurationSeconds, 7.5, ExactTolerance);
			TestNearlyEqual(TEXT("Saved distance at the transition"), Trajectory.SpeedProfile.GetDistanceAtTime(2.5), 500.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved speed at the end of the distance path"), Trajectory.SpeedProfile.GetSpeedAtTime(7.5, false), 0.0, ExactTolerance);
		}
	}

	// A saved circle with nothing but defaults: one lap around the path actor at 5 km/h, starting on its X axis toward Y.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyCircularTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyCircularTrajectoryData>());
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		TestTrue(TEXT("A saved circle is centered on the path actor"), Generator->GetPlacement() == EAnimGenOfflineTrajectoryCirclePlacement::CenterAtPathActor);
		TestNearlyEqual(TEXT("The saved speed in km/h becomes cm/s"), Generator->GetSpeedProfile().Speed, 5.0 * 100000.0 / 3600.0, 1.0e-6);
		if (TestTrue(TEXT("The saved default circle builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Saved lap duration"), Trajectory.DurationSeconds, UE_DOUBLE_TWO_PI * 200.0 / (5.0 * 100000.0 / 3600.0), 1.0e-6);
			TestTrue(TEXT("The saved circle starts on the X axis"), Trajectory.SplinePoints[0].GetLocation().Equals(FVector(200.0, 0.0, 0.0), 1.0e-6));
			TestNearlyEqual(TEXT("The saved actor yaw at the start"), FRotator::NormalizeAxis(Trajectory.SplinePoints[0].Rotator().Yaw), 0.0, 1.0e-4);

			// Such data describes points at the radius times the cosine and the sine of the covered angle.
			const int32 NumPoints = Trajectory.SplinePoints.Num();
			for (int32 PointIndex = 0; PointIndex < NumPoints; ++PointIndex)
			{
				const double Radians = UE_DOUBLE_TWO_PI * static_cast<double>(PointIndex) / static_cast<double>(NumPoints - 1);
				if (!Trajectory.SplinePoints[PointIndex].GetLocation().Equals(FVector(200.0 * FMath::Cos(Radians), 200.0 * FMath::Sin(Radians), 0.0), 1.0e-6))
				{
					AddError(TEXT("A point of the saved circle moved"));
					break;
				}
			}
		}
	}

	// A saved half circle with other values, with a float radius, without alignment and without point reduction.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyCircularTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyCircularTrajectoryData>());
		Legacy->Radius = 300.0f;
		Legacy->Degrees = 180.0f;
		Legacy->Velocity = 10.0f;
		Legacy->ActorRotationOffset = 30.0f;
		Legacy->bAlignRotation = false;
		Legacy->ReductionSettings.bReduceSplinePoints = false;
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		TestNearlyEqual(TEXT("The saved float radius is kept"), Generator->GetRadius(), 300.0, 1.0e-6);
		TestNearlyEqual(TEXT("The saved degrees are the arc angle"), Generator->GetArcAngle(), 180.0, 1.0e-6);
		TestTrue(TEXT("A saved circle without alignment keeps one rotation"), Generator->GetFacing() == EAnimGenOfflineTrajectoryFacing::Character);
		TestTrue(TEXT("A saved circle without point reduction is as fine as it gets"), Generator->GetMaxPathError() < 0.01);
		if (TestTrue(TEXT("The saved half circle builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestTrue(TEXT("The saved half circle ends opposite its start"), Trajectory.SplinePoints.Last().GetLocation().Equals(FVector(-300.0, 0.0, 0.0), 1.0e-6));
			TestNearlyEqual(TEXT("The saved fixed rotation is the actor yaw"), FRotator::NormalizeAxis(Trajectory.SplinePoints.Last().Rotator().Yaw), 30.0, 1.0e-4);
		}
	}

	// A slow down to a stop over the whole distance: 1000 cm from 200 cm/s takes 10 seconds.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyStraightTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyStraightTrajectoryData>());
		Legacy->Mode = EAnimGenOfflineTrajectoryMode::Distance;
		Legacy->Distance = 1000.0;
		Legacy->StartSpeed = 200.0;
		Legacy->TargetSpeed = 0.0;
		Legacy->TransitionPoint = 0.0;
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		if (TestTrue(TEXT("A saved slow down over the whole distance builds"), Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error)))
		{
			TestNearlyEqual(TEXT("Saved slow down duration"), Trajectory.DurationSeconds, 10.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved slow down speed at the start"), Trajectory.SpeedProfile.GetSpeedAtTime(0.0), 200.0, ExactTolerance);
			TestNearlyEqual(TEXT("Saved slow down speed halfway the time"), Trajectory.SpeedProfile.GetSpeedAtTime(5.0), 100.0, ExactTolerance);
			TestTrue(TEXT("A saved setup uses every value it converts to"), Trajectory.Notes.IsEmpty());
		}
	}

	// Every setup such data can hold: each mode, start and target speeds of zero and above, and a transition point at the
	// start, in the middle and at the end. Each one that describes a path gives its length and duration, the others are refused.
	{
		const EAnimGenOfflineTrajectoryMode SavedModes[] = {EAnimGenOfflineTrajectoryMode::Duration, EAnimGenOfflineTrajectoryMode::Distance};
		const double SavedStartSpeeds[] = {0.0, 150.0};
		const double SavedTargetSpeeds[] = {0.0, 300.0};
		const double SavedTransitionPoints[] = {0.0, 40.0, 100.0};
		constexpr double SavedDuration = 4.0;
		constexpr double SavedDistance = 900.0;
		for (const EAnimGenOfflineTrajectoryMode SavedMode : SavedModes)
		{
			for (const double SavedStartSpeed : SavedStartSpeeds)
			{
				for (const double SavedTargetSpeed : SavedTargetSpeeds)
				{
					for (const double SavedTransitionPoint : SavedTransitionPoints)
					{
						// The path the saved values describe: the start speed up to the transition point, then an even change to the
						// target speed. A start speed of zero has no part at one speed, whatever the transition point says.
						const bool bUsesDistance = SavedMode == EAnimGenOfflineTrajectoryMode::Distance;
						const double ConstantFraction = SavedStartSpeed > 0.0 ? SavedTransitionPoint / 100.0 : 0.0;
						const double SpeedSum = SavedStartSpeed + SavedTargetSpeed;
						double ConstantSeconds = SavedDuration * ConstantFraction;
						double RampSeconds = SavedDuration * (1.0 - ConstantFraction);
						if (bUsesDistance)
						{
							ConstantSeconds = SavedStartSpeed > 0.0 ? SavedDistance * ConstantFraction / SavedStartSpeed : 0.0;
							RampSeconds = SpeedSum > 0.0 ? 2.0 * SavedDistance * (1.0 - ConstantFraction) / SpeedSum : 0.0;
						}
						const double ExpectedDuration = ConstantSeconds + RampSeconds;
						const double ExpectedLength = SavedStartSpeed * ConstantSeconds + 0.5 * SpeedSum * RampSeconds;
						const double ExpectedEndSpeed = RampSeconds > 0.0 ? SavedTargetSpeed : SavedStartSpeed;
						const bool bDescribesAPath = ExpectedDuration > 1.0e-3 && ExpectedLength > 1.0e-3;

						const TStrongObjectPtr<UAnimGenOfflineLegacyStraightTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyStraightTrajectoryData>());
						Legacy->Mode = SavedMode;
						Legacy->Duration = SavedDuration;
						Legacy->Distance = SavedDistance;
						Legacy->StartSpeed = SavedStartSpeed;
						Legacy->TargetSpeed = SavedTargetSpeed;
						Legacy->TransitionPoint = SavedTransitionPoint;
						const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
						LoadLegacyData(*this, *Legacy, *Generator);
						const bool bBuilt = Generator->BuildTrajectory(MakeBuildInput(5.0), Trajectory, Error);
						const bool bIsRight = bDescribesAPath
							? bBuilt && FMath::IsNearlyEqual(Trajectory.DurationSeconds, ExpectedDuration, 1.0e-6)
								&& FMath::IsNearlyEqual(Trajectory.PathLength, ExpectedLength, 1.0e-6)
								&& FMath::IsNearlyEqual(Trajectory.SpeedProfile.GetSpeedAtTime(0.0), SavedStartSpeed, 1.0e-6)
								&& FMath::IsNearlyEqual(Trajectory.SpeedProfile.GetSpeedAtTime(ExpectedDuration, false), ExpectedEndSpeed, 1.0e-6)
							: !bBuilt && !Error.IsEmpty();
						if (!bIsRight)
						{
							AddError(FString::Printf(
								TEXT("Saved setup %s, start %.0f, target %.0f, transition %.0f: built %d with %.4f cm in %.4f s, the saved values describe %.4f cm in %.4f s. %s"),
								bUsesDistance ? TEXT("Distance") : TEXT("Duration"), SavedStartSpeed, SavedTargetSpeed, SavedTransitionPoint,
								bBuilt ? 1 : 0, Trajectory.PathLength, Trajectory.DurationSeconds, ExpectedLength, ExpectedDuration, *Error));
						}
					}
				}
			}
		}
	}

	// A saved circle on a model that faces X starts a quarter turn from where it starts on a model that faces Y, because the
	// path is relative to the real facing axis.
	{
		const TStrongObjectPtr<UAnimGenOfflineLegacyCircularTrajectoryData> Legacy(NewObject<UAnimGenOfflineLegacyCircularTrajectoryData>());
		const TStrongObjectPtr<UAnimGenOfflineCircularTrajectoryGenerator> Generator(NewObject<UAnimGenOfflineCircularTrajectoryGenerator>());
		LoadLegacyData(*this, *Legacy, *Generator);
		if (TestTrue(TEXT("A saved circle builds for a model that faces X"), Generator->BuildTrajectory(MakeBuildInput(5.0, 0.0), Trajectory, Error)))
		{
			TestTrue(TEXT("A saved circle starts behind the center for a model that faces X"), Trajectory.SplinePoints[0].GetLocation().Equals(FVector(0.0, -200.0, 0.0), 1.0e-6));
			TestTrue(TEXT("A saved circle starts along X for a model that faces X"), IsYawNear(GetFacingYaw(Trajectory.SplinePoints[0], 0.0), 0.0));
		}
	}


	// Data the current generator saves loads as it was saved.
	{
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Saved(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		Saved->SetMode(EAnimGenOfflineTrajectoryMode::DistanceAndDuration);
		Saved->SetDistance(321.0);
		Saved->SetDuration(4.5);
		Saved->SetFacing(EAnimGenOfflineTrajectoryFacing::World, Saved->GetFacingAngle());
		Saved->SetFacing(Saved->GetFacing(), 12.0);
		Saved->GetSpeedProfile().AccelerationDuration = 0.75;
		Saved->GetSpeedProfile().HoldDurationAtEnd = 1.25;
		const TStrongObjectPtr<UAnimGenOfflineStraightTrajectoryGenerator> Loaded(NewObject<UAnimGenOfflineStraightTrajectoryGenerator>());
		TestTrue(TEXT("Current data loads without errors"), SaveAndLoad(*Saved, *Loaded, false));
		TestTrue(TEXT("Current data keeps its mode and facing"), Loaded->GetMode() == EAnimGenOfflineTrajectoryMode::DistanceAndDuration
			&& Loaded->GetFacing() == EAnimGenOfflineTrajectoryFacing::World);
		TestTrue(TEXT("Current data keeps its numbers"), Loaded->GetDistance() == 321.0 && Loaded->GetDuration() == 4.5 && Loaded->GetFacingAngle() == 12.0
			&& Loaded->GetSpeedProfile().AccelerationDuration == 0.75 && Loaded->GetSpeedProfile().HoldDurationAtEnd == 1.25 && Loaded->GetSpeedProfile().Speed == WalkSpeed);
	}
	return true;
}

// 1. Create a plugin character with a rail in its own sequence with automatic generation suppressed, and generate a quarter circle in a section that starts at 0.5 s.
// 2. Generate a straight path with holds and ramps over it and verify both ranges, two linear spline points, six rail keys, and the mount and the sampled character against the profile.
// 3. Undo and verify the range, spline and rail keys of the quarter circle return, then redo and verify the straight path returns.
// 4. Generate a straight path that turns three quarters along it and verify the rail yaw between points and the turn of the sampled character.
// 5. Generate a half circle over it and verify it replaces spline and rail keys and that the rail follows and faces along the arc.
// 6. Cleanup closes the sequence, resets the undo history, unregisters the test generator and restores generation suppression and live update.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectorySequencerTest, "Animation.AnimGenOffline.Core.Trajectory.GenerateUndoAndReplace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectorySequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::TrajectoryGenerators;

	const TSharedRef<FTrajectorySequenceState> State = MakeShared<FTrajectorySequenceState>();
	if (!State->Initialize(*this, TEXT("LS_TrajectoryGenerators")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			AAnimGenOfflineSplineActor* Rail = State->Creation.SplineActor.Get();
			const UMovieScene3DAttachSection* AttachSection = State->Creation.AttachSection.Get();
			const UMovieScene3DAttachTrack* AttachTrack = State->Creation.AttachTrack.Get();
			const UMovieScene* MovieScene = State->Sequence->GetMovieScene();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			if (!TestNotNull(TEXT("Generator section exists"), Section) || !Section || !TestNotNull(TEXT("Rail exists"), Rail) || !Rail
				|| !TestNotNull(TEXT("Attach section exists"), AttachSection) || !AttachSection || !TestNotNull(TEXT("Attach track exists"), AttachTrack) || !AttachTrack
				|| !TestNotNull(TEXT("Movie scene exists"), MovieScene) || !MovieScene || !TestTrue(TEXT("Sequencer exists"), Sequencer.IsValid()) || !GEditor)
			{
				return true;
			}
			UCineSplineComponent* Spline = Rail->GetSplineComponent();
			USceneComponent* Mount = Rail->GetDefaultAttachComponent();
			AActor* RailActor = Rail;
			if (!TestNotNull(TEXT("Spline exists"), Spline) || !Spline || !TestNotNull(TEXT("Rail mount exists"), Mount) || !Mount)
			{
				return true;
			}

			// The section starts half a second into the sequence and is 4 seconds long before a trajectory resizes it.
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameNumber StartTick = TickResolution.AsFrameNumber(0.5);
			Section->SetRange(TRange<FFrameNumber>(StartTick, StartTick + TickResolution.AsFrameNumber(4.0)));
			const FTransform RailToWorld = Spline->GetComponentTransform();
			const double RailYaw = RailToWorld.Rotator().Yaw;
			const FFrameRate ModelRate(30, 1);
			FText GenerateError;
			int32 NumRailSections = 0;

			// The path before: a quarter circle with a speed up, which differs from the straight path in its points, its keys and its duration.
			UAnimGenOfflineCircularTrajectoryGenerator* Before = NewObject<UAnimGenOfflineCircularTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
			Before->SetRadius(100.0);
			Before->SetArcAngle(90.0);
			Before->SetSnapToFrames(false);
			Before->GetSpeedProfile().Speed = 100.0;
			Before->GetSpeedProfile().AccelerationDuration = 0.5;
			Section->SetTrajectoryGenerator(Before, false);
			if (!TestTrue(TEXT("The path before generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				AddError(GenerateError.ToString());
				return true;
			}
			const TRange<FFrameNumber> RangeBefore = Section->GetRange();
			const int32 NumSplinePointsBefore = Spline->GetNumberOfSplinePoints();
			const FVector LastPointBefore = Spline->GetLocationAtSplinePoint(NumSplinePointsBefore - 1, ESplineCoordinateSpace::Local);
			const FMovieSceneFloatChannel* RailChannelBefore = State->FindRailChannel(NumRailSections);
			const int32 NumRailKeysBefore = RailChannelBefore ? RailChannelBefore->GetNumKeys() : 0;

			// The test model faces along X, so the quarter circle to the right ends 100 cm forward and 100 cm to the right.
			TestTrue(TEXT("The path before is a quarter circle with three rail keys"), NumSplinePointsBefore > 2 && NumRailKeysBefore == 3
				&& LastPointBefore.Equals(FVector(100.0, 100.0, 0.0), 1.0e-3));

			// Stand 0.5 s, speed up 1 s, move 2 s at 200 cm/s, slow down 1 s, stand 0.5 s: 5 seconds for 600 cm.
			UAnimGenOfflineStraightTrajectoryGenerator* Straight = NewObject<UAnimGenOfflineStraightTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
			Straight->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
			Straight->SetDistance(600.0);
			Straight->GetSpeedProfile().Speed = 200.0;
			Straight->GetSpeedProfile().AccelerationDuration = 1.0;
			Straight->GetSpeedProfile().DecelerationDuration = 1.0;
			Straight->GetSpeedProfile().HoldDurationAtStart = 0.5;
			Straight->GetSpeedProfile().HoldDurationAtEnd = 0.5;
			Section->SetTrajectoryGenerator(Straight, false);
			if (!TestTrue(TEXT("The straight trajectory generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				AddError(GenerateError.ToString());
				return true;
			}

			const TRange<FFrameNumber> ExpectedRange = FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, 5.0);
			TestTrue(TEXT("The section is resized from its own start"), Section->GetRange() == ExpectedRange);
			TestTrue(TEXT("The attach section follows the section"), AttachSection->GetRange() == ExpectedRange);
			TestEqual(TEXT("A straight path has two spline points"), Spline->GetNumberOfSplinePoints(), 2);
			TestTrue(TEXT("The spline points are linear"), Spline->GetSplinePointType(0) == ESplinePointType::Linear);
			TestTrue(TEXT("The spline ends 600 cm forward"),
				Spline->GetLocationAtSplinePoint(1, ESplineCoordinateSpace::Local).Equals(FVector(600.0, 0.0, 0.0), 1.0e-3));
			TestNearlyEqual(TEXT("The spline is as long as the path"), static_cast<double>(Spline->GetSplineLength()), 600.0, 1.0e-2);

			FTrajectoryBuildOutput Expected;
			FString BuildError;
			FTrajectoryBuildInput Input = MakeBuildInput(4.0, 0.0);
			Input.DisplayRate = MovieScene->GetDisplayRate();
			if (!TestTrue(TEXT("The same settings build outside Sequencer"), Straight->BuildTrajectory(Input, Expected, BuildError)))
			{
				return true;
			}
			const FMovieSceneFloatChannel* RailChannel = State->FindRailChannel(NumRailSections);
			if (!TestNotNull(TEXT("The rail position is keyed"), RailChannel) || !RailChannel)
			{
				return true;
			}
			TestEqual(TEXT("The rail position has one section"), NumRailSections, 1);
			TestEqual(TEXT("The rail has one key per phase boundary"), RailChannel->GetNumKeys(), 6);
			TestTrue(TEXT("The rail keys span the section"), RailChannel->GetNumKeys() > 0 && RailChannel->GetTimes()[0] == ExpectedRange.GetLowerBoundValue()
				&& RailChannel->GetTimes().Last() == ExpectedRange.GetUpperBoundValue());

			// The rail puts its mount at the covered distance along the spline, which is what moves the character.
			const double SampleSeconds[] = {0.0, 0.25, 0.5, 1.0, 1.5, 2.5, 3.5, 4.0, 4.5, 4.75};
			for (const double SampleSecond : SampleSeconds)
			{
				float Fraction = -1.0f;
				RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(SampleSecond)), Fraction);
				const double ExpectedDistance = Expected.SpeedProfile.GetDistanceAtTime(SampleSecond);
				Rail->CurrentPositionOnRail = Fraction;
				RailActor->Tick(0.0f);
				const FVector ExpectedLocation = RailToWorld.TransformPosition(FVector(ExpectedDistance, 0.0, 0.0));
				if (!Mount->GetComponentLocation().Equals(ExpectedLocation, 0.01))
				{
					AddError(FString::Printf(TEXT("At %.2f s the rail is at %s, the profile at %s"), SampleSecond,
						*Mount->GetComponentLocation().ToString(), *ExpectedLocation.ToString()));
				}
			}

			// A generation reads the path by sampling the character on the frames of its model. Those samples follow the profile.
			TArray<FTransform> SampledTransforms;
			if (TestTrue(TEXT("The character is sampled along the path"), FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, SampledTransforms, ModelRate))
				&& TestEqual(TEXT("One sample per model frame"), SampledTransforms.Num(), 150))
			{
				const FVector FirstLocation = SampledTransforms[0].GetLocation();
				double PreviousDistance = 0.0;
				for (int32 FrameIndex = 0; FrameIndex < SampledTransforms.Num(); ++FrameIndex)
				{
					const double Time = static_cast<double>(FrameIndex) / 30.0;
					const double Distance = FVector::Dist(SampledTransforms[FrameIndex].GetLocation(), FirstLocation);
					const double ExpectedDistance = Expected.SpeedProfile.GetDistanceAtTime(Time);
					const double ExpectedStep = ExpectedDistance - Expected.SpeedProfile.GetDistanceAtTime(Time - 1.0 / 30.0);
					if (!FMath::IsNearlyEqual(Distance, ExpectedDistance, 0.05) || !FMath::IsNearlyEqual(Distance - PreviousDistance, ExpectedStep, 0.05))
					{
						AddError(FString::Printf(TEXT("Model frame %d: the character is %.4f cm along the path and moved %.4f cm, the profile gives %.4f and %.4f"),
							FrameIndex, Distance, Distance - PreviousDistance, ExpectedDistance, ExpectedStep));
						break;
					}
					PreviousDistance = Distance;
				}
				TestTrue(TEXT("The character keeps one heading on a straight path"),
					IsYawNear(SampledTransforms.Last().Rotator().Yaw, SampledTransforms[0].Rotator().Yaw, 0.01));
			}

			// Undo puts back the quarter circle: its range, its points where they were and its rail keys. Redo brings the straight path back.
			if (TestTrue(TEXT("The trajectory can be undone"), GEditor->UndoTransaction()))
			{
				const FMovieSceneFloatChannel* UndoneChannel = State->FindRailChannel(NumRailSections);
				const int32 NumUndonePoints = Spline->GetNumberOfSplinePoints();
				TestTrue(TEXT("Undo restores the section range"), Section->GetRange() == RangeBefore);
				TestTrue(TEXT("Undo restores the attach range"), AttachSection->GetRange() == RangeBefore);
				TestEqual(TEXT("Undo restores the number of spline points"), NumUndonePoints, NumSplinePointsBefore);
				TestTrue(TEXT("Undo restores the place of the spline points"), NumUndonePoints == NumSplinePointsBefore
					&& Spline->GetLocationAtSplinePoint(NumUndonePoints - 1, ESplineCoordinateSpace::Local).Equals(LastPointBefore, 1.0e-3));
				TestEqual(TEXT("Undo restores the rail keys"), UndoneChannel ? UndoneChannel->GetNumKeys() : -1, NumRailKeysBefore);
				if (TestTrue(TEXT("The trajectory can be redone"), GEditor->RedoTransaction()))
				{
					const FMovieSceneFloatChannel* RedoneChannel = State->FindRailChannel(NumRailSections);
					TestTrue(TEXT("Redo restores the resized range"), Section->GetRange() == ExpectedRange);
					TestEqual(TEXT("Redo restores the rail keys"), RedoneChannel ? RedoneChannel->GetNumKeys() : -1, 6);
					TestTrue(TEXT("Redo restores the spline"),
						Spline->GetNumberOfSplinePoints() == 2 && Spline->GetLocationAtSplinePoint(1, ESplineCoordinateSpace::Local).Equals(FVector(600.0, 0.0, 0.0), 1.0e-3));
				}
			}

			// A facing that turns three quarters of a turn along the path, read through the rail at the spline points and between them,
			// and on the sampled character. A turn the long way around or a wrong sign shows between two points.
			UAnimGenOfflineStraightTrajectoryGenerator* Turning = NewObject<UAnimGenOfflineStraightTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
			Turning->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
			Turning->SetDistance(600.0);
			Turning->GetSpeedProfile().Speed = 200.0;
			Turning->SetTurnAlongPath(true, 270.0);
			Section->SetTrajectoryGenerator(Turning, false);
			if (TestTrue(TEXT("The turning path generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				TestEqual(TEXT("A turn of three quarters has four spline points"), Spline->GetNumberOfSplinePoints(), 4);
				const double TurnFractions[] = {0.0, 1.0 / 6.0, 1.0 / 3.0, 0.5, 5.0 / 6.0, 1.0};
				for (const double TurnFraction : TurnFractions)
				{
					Rail->CurrentPositionOnRail = static_cast<float>(TurnFraction);
					RailActor->Tick(0.0f);
					if (!IsYawNear(Mount->GetComponentRotation().Yaw, RailYaw + 270.0 * TurnFraction, 0.05))
					{
						AddError(FString::Printf(TEXT("At %.3f of the turning path the rail has a yaw of %.3f, the facing asks for %.3f"), TurnFraction,
							Mount->GetComponentRotation().Yaw, FRotator::NormalizeAxis(RailYaw + 270.0 * TurnFraction)));
					}
				}
				TArray<FTransform> TurningTransforms;
				if (TestTrue(TEXT("The character is sampled along the turning path"),
					FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, TurningTransforms, ModelRate))
					&& TestEqual(TEXT("One sample per model frame of the turning path"), TurningTransforms.Num(), 90))
				{
					// At one speed the turn is even in time: 3 degrees per frame.
					const int32 TurnFrames[] = {15, 45, 75};
					for (const int32 TurnFrame : TurnFrames)
					{
						const double TurnedYaw = TurningTransforms[TurnFrame].Rotator().Yaw - TurningTransforms[0].Rotator().Yaw;
						TestTrue(TEXT("The sampled character has turned with the path"), IsYawNear(TurnedYaw, 3.0 * static_cast<double>(TurnFrame), 0.5));
					}
				}
			}

			// A half circle generated over the path replaces all of it.
			UAnimGenOfflineCircularTrajectoryGenerator* Circle = NewObject<UAnimGenOfflineCircularTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
			Circle->SetRadius(150.0);
			Circle->SetArcAngle(180.0);
			Circle->SetSnapToFrames(false);
			Circle->GetSpeedProfile().Speed = 100.0;
			Section->SetTrajectoryGenerator(Circle, false);
			if (!TestTrue(TEXT("The circle generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				AddError(GenerateError.ToString());
				return true;
			}
			FTrajectoryBuildOutput ExpectedCircle;
			if (TestTrue(TEXT("The circle builds outside Sequencer"), Circle->BuildTrajectory(Input, ExpectedCircle, BuildError)))
			{
				const FMovieSceneFloatChannel* CircleChannel = State->FindRailChannel(NumRailSections);
				TestEqual(TEXT("The spline holds the points of the circle only"), Spline->GetNumberOfSplinePoints(), ExpectedCircle.SplinePoints.Num());
				TestEqual(TEXT("The rail position still has one section"), NumRailSections, 1);
				TestEqual(TEXT("The attach track still has one section"), AttachTrack->GetAllSections().Num(), 1);
				TestEqual(TEXT("A constant speed without snapping leaves two rail keys"), CircleChannel ? CircleChannel->GetNumKeys() : -1, 2);
				TestTrue(TEXT("The section has the duration of the circle"),
					Section->GetRange() == FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, ExpectedCircle.DurationSeconds));
				TestTrue(TEXT("The spline ends across the circle"), Spline->GetLocationAtSplinePoint(Spline->GetNumberOfSplinePoints() - 1, ESplineCoordinateSpace::Local)
					.Equals(ExpectedCircle.SplinePoints.Last().GetLocation(), 1.0e-3));

				// Halfway the time of a constant speed the rail is a quarter turn into the half circle and faces along it.
				float Fraction = -1.0f;
				if (CircleChannel)
				{
					CircleChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(0.5 * UE_DOUBLE_PI * 150.0 / 100.0)), Fraction);
				}
				Rail->CurrentPositionOnRail = Fraction;
				RailActor->Tick(0.0f);
				TestTrue(TEXT("The rail follows the circle"),
					Mount->GetComponentLocation().Equals(RailToWorld.TransformPosition(FVector(150.0, 150.0, 0.0)), FMath::Max(Circle->GetMaxPathError(), 0.05)));
				TestTrue(TEXT("The rail faces along the circle"), IsYawNear(Mount->GetComponentRotation().Yaw, RailYaw + 90.0, 0.1));

				// Along the whole arc the rail is on the circle at the angle its position says, and faces along it there.
				const double ArcFractions[] = {0.1, 0.25, 0.4, 0.6, 0.75, 0.9, 1.0};
				for (const double ArcFraction : ArcFractions)
				{
					const double ArcRadians = UE_DOUBLE_PI * ArcFraction;
					const FVector ExpectedLocation(150.0 * FMath::Sin(ArcRadians), 150.0 - 150.0 * FMath::Cos(ArcRadians), 0.0);
					Rail->CurrentPositionOnRail = static_cast<float>(ArcFraction);
					RailActor->Tick(0.0f);
					if (!Mount->GetComponentLocation().Equals(RailToWorld.TransformPosition(ExpectedLocation), Circle->GetMaxPathError() + 0.05)
						|| !IsYawNear(Mount->GetComponentRotation().Yaw, RailYaw + 180.0 * ArcFraction, 2.5))
					{
						AddError(FString::Printf(TEXT("At %.2f of the half circle the rail is at %s with a yaw of %.2f"), ArcFraction,
							*Mount->GetComponentLocation().ToString(), Mount->GetComponentRotation().Yaw));
					}
				}
			}
			return true;
		}));
	return true;
}

// 1. Create a plugin character in its own sequence, generate a 400 cm straight path to keep and snapshot both ranges, spline, rail keys and undo history.
// 2. Refuse holds longer than the section through the editor helper, and a circle at zero speed and too long holds through the scripting subsystem.
// 3. Verify each refusal gives its reason and leaves the snapshot, the generator of the section and its values unchanged.
// 4. Call the generator directly with a spline that is not bound and verify it is refused before its first change.
// 5. Lock the section, verify a resizing generation is refused and leaves ranges, spline and rail keys, then verify the kept path still generates.
// 6. Cleanup closes the sequence, resets the undo history, unregisters the test generator and restores generation suppression and live update.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryRefusalTest, "Animation.AnimGenOffline.Core.Trajectory.RefusedGenerationChangesNothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryRefusalTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::TrajectoryGenerators;

	const TSharedRef<FTrajectorySequenceState> State = MakeShared<FTrajectorySequenceState>();
	if (!State->Initialize(*this, TEXT("LS_TrajectoryRefusal")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			const UMovieScene* MovieScene = State->Sequence->GetMovieScene();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			UAnimGenOfflineScriptingSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAnimGenOfflineScriptingSubsystem>() : nullptr;
			if (!TestNotNull(TEXT("Generator section exists"), Section) || !Section || !TestNotNull(TEXT("Movie scene exists"), MovieScene) || !MovieScene
				|| !TestTrue(TEXT("Sequencer exists"), Sequencer.IsValid()) || !TestNotNull(TEXT("Scripting subsystem exists"), Subsystem) || !Subsystem)
			{
				return true;
			}

			// A path to keep: 400 cm at 100 cm/s in a section that starts half a second into the sequence.
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameNumber StartTick = TickResolution.AsFrameNumber(0.5);
			Section->SetRange(TRange<FFrameNumber>(StartTick, StartTick + TickResolution.AsFrameNumber(2.0)));
			UAnimGenOfflineStraightTrajectoryGenerator* Straight = NewObject<UAnimGenOfflineStraightTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
			Straight->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
			Straight->SetDistance(400.0);
			Straight->GetSpeedProfile().Speed = 100.0;
			Section->SetTrajectoryGenerator(Straight, false);
			FText GenerateError;
			if (!TestTrue(TEXT("The path to keep generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
			{
				AddError(GenerateError.ToString());
				return true;
			}
			const FPathSnapshot SnapshotBefore = State->TakeSnapshot();
			TestTrue(TEXT("The path to keep is 400 cm in 4 seconds"), SnapshotBefore.NumSplinePoints == 2 && SnapshotBefore.NumRailKeys == 2
				&& SnapshotBefore.LastSplinePoint.Equals(FVector(400.0, 0.0, 0.0), 1.0e-3)
				&& SnapshotBefore.SectionRange == FAnimGenOfflineHelpers::CalcSectionRange(MovieScene, StartTick, 4.0));

			// Through the editor helper: holds of 6 seconds in a section of 4 seconds leave no time to move.
			Straight->SetMode(EAnimGenOfflineTrajectoryMode::SectionLength);
			Straight->GetSpeedProfile().HoldDurationAtStart = 3.0;
			Straight->GetSpeedProfile().HoldDurationAtEnd = 3.0;
			TestFalse(TEXT("Holds longer than the section are refused"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError));
			TestTrue(TEXT("The refusal says why"), GenerateError.ToString().Contains(TEXT("leaves no time to move")));
			TestTrue(TEXT("A generation the editor helper refuses changes nothing"), State->TakeSnapshot() == SnapshotBefore);

			// Through the scripting subsystem with another class: the generator of the section is not replaced.
			Straight->SetMode(EAnimGenOfflineTrajectoryMode::Distance);
			Straight->GetSpeedProfile().HoldDurationAtStart = 0.0;
			Straight->GetSpeedProfile().HoldDurationAtEnd = 0.0;
			// A script error raised outside a script logs its message and an empty script call stack.
			AddExpectedMessagePlain(TEXT("Script call stack"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
			AddExpectedMessagePlain(TEXT("Speed must be above zero"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A script that asks for a circle at a speed of zero is refused"),
				Subsystem->GenerateTrajectory(Section, UAnimGenOfflineCircularTrajectoryGenerator::StaticClass(), TEXT("{\"SpeedProfile\": {\"Speed\": 0}}")).IsEmpty());
			TestTrue(TEXT("A refused script leaves the generator of the section in place"), Section->GetTrajectoryGenerator() == Straight);
			TestTrue(TEXT("A refused script with another class changes nothing"), State->TakeSnapshot() == SnapshotBefore);

			// Through the scripting subsystem with values for the generator the section has: the values are not taken over.
			AddExpectedMessagePlain(TEXT("leaves no time to move"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
			TestTrue(TEXT("A script that asks for holds longer than the section is refused"), Subsystem->GenerateTrajectory(Section, nullptr,
				TEXT("{\"Mode\": \"SectionLength\", \"SpeedProfile\": {\"HoldDurationAtStart\": 3, \"HoldDurationAtEnd\": 3}}")).IsEmpty());
			TestTrue(TEXT("A refused script leaves the values of the generator as they were"), Straight->GetMode() == EAnimGenOfflineTrajectoryMode::Distance
				&& Straight->GetSpeedProfile().HoldDurationAtStart == 0.0 && Straight->GetSpeedProfile().HoldDurationAtEnd == 0.0 && Straight->GetDistance() == 400.0);
			TestTrue(TEXT("A refused script with values changes nothing"), State->TakeSnapshot() == SnapshotBefore);

			// A spline that is not bound in the sequence cannot be driven. A direct call with one stops before its first change,
			// where the section would otherwise have taken the range of the longer path.
			UCineSplineComponent* UnboundSpline = NewObject<UCineSplineComponent>(GetTransientPackage(), NAME_None, RF_Transient);
			UMovieScene3DAttachSection* AttachSection = State->Creation.AttachSection.Get();
			UMovieScene* SectionMovieScene = Section->GetTypedOuter<UMovieScene>();
			if (!TestNotNull(TEXT("Unbound spline exists"), UnboundSpline) || !UnboundSpline || !TestNotNull(TEXT("Attach section exists"), AttachSection) || !AttachSection
				|| !TestNotNull(TEXT("The section has a movie scene"), SectionMovieScene) || !SectionMovieScene)
			{
				return true;
			}
			const int32 NumUnboundPoints = UnboundSpline->GetNumberOfSplinePoints();
			Straight->SetDistance(600.0);
			AddExpectedMessagePlain(TEXT("is not bound in the sequence"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			TestFalse(TEXT("A spline that is not bound in the sequence is refused"),
				Straight->GenerateTrajectorySpline(SectionMovieScene, *UnboundSpline, *Section, *AttachSection));
			TestEqual(TEXT("A refused spline keeps its points"), UnboundSpline->GetNumberOfSplinePoints(), NumUnboundPoints);
			TestTrue(TEXT("A generation refused for its spline changes nothing"), State->TakeSnapshot() == SnapshotBefore);

			// A locked section does not take a new range. A generation that resizes it stops there, so the path stays whole.
			// The editor helper has opened its transaction by then, which is why the undo history is left out of this comparison.
			Section->SetIsLocked(true);
			AddExpectedMessagePlain(TEXT("it may be locked"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			TestFalse(TEXT("A generation that would resize a locked section is refused"),
				FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError));
			Section->SetIsLocked(false);
			const FPathSnapshot SnapshotLocked = State->TakeSnapshot();
			TestTrue(TEXT("A generation refused by a locked section leaves both ranges, the spline and the rail keys as they were"),
				SnapshotLocked.SectionRange == SnapshotBefore.SectionRange && SnapshotLocked.AttachRange == SnapshotBefore.AttachRange
				&& SnapshotLocked.NumSplinePoints == SnapshotBefore.NumSplinePoints && SnapshotLocked.LastSplinePoint.Equals(SnapshotBefore.LastSplinePoint, 1.0e-6)
				&& SnapshotLocked.NumRailKeys == SnapshotBefore.NumRailKeys && SnapshotLocked.NumRailSections == SnapshotBefore.NumRailSections);
			Straight->SetDistance(400.0);

			// The same path still generates after the refusals.
			TestTrue(TEXT("The kept generator still generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError));
			return true;
		}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
