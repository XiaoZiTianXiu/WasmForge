// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineImportedTrajectoryGenerator.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflineSplineHelpers.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CineSplineComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SplineComponent.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Templates/Function.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tests/AutomationCommon.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::AnimGenOffline::Tests::ImportedTrajectory
{
	// The distance along the path, in cm, a rail built from exact samples may be away from the samples at any time.
	// It is the key tolerance of the generator plus the precision of the float rail position.
	constexpr double ExactDistanceTolerance = 0.002;

	// The distance, in cm, the rail may put the character from the sampled root of a source that moves along one line.
	constexpr double StraightLocationTolerance = 0.05;

	// What the rail may add, in cm, to the position error the point reduction allows on a source that curves.
	constexpr double CurvedLocationMargin = 0.02;

	// The distance, in cm, a root sampled from a compressed animation may be away from the keys the animation was built from.
	constexpr double CompressionTolerance = 0.5;

	// The angle, in degrees, the facing on the rail may be away from the sampled root. The point reduction allows 0.1 of it.
	constexpr double FacingTolerance = 0.5;

	// The sources of the generation test, in the order their animations are built in.
	constexpr int32 StandMoveStandSource = 0;
	constexpr int32 SpeedingUpSource = 1;
	constexpr int32 NoTravelSource = 2;
	constexpr int32 OneFrameSource = 3;
	constexpr int32 LongWalkSource = 4;
	constexpr int32 CurvedSource = 5;
	constexpr int32 BackStepSource = 6;

	// The speed of the long walk in cm per second and the number of its samples: 10 seconds at 30 per second.
	constexpr double LongWalkSpeed = 140.0;
	constexpr int32 NumLongWalkSamples = 301;

	// The curved source has this many samples: 2 seconds at 30 per second.
	constexpr int32 NumCurvedSamples = 61;

	// A root that stands for a second, moves 200 cm in a second and stands for a second, sampled at 30 per second.
	double GetStandMoveStandDistance(double Time)
	{
		return 200.0 * FMath::Clamp(Time - 1.0, 0.0, 1.0);
	}

	// A root that speeds up evenly from standing still: 100 cm times the square of the time.
	double GetSpeedingUpDistance(double Time)
	{
		return 100.0 * Time * Time;
	}

	// A root that walks 100 cm in a second, steps back 40 cm in 0.8 seconds and walks on to 200 cm in a second, all on one line.
	double GetBackStepDistance(double Time)
	{
		if (Time <= 1.0)
		{
			return 100.0 * Time;
		}
		if (Time <= 1.8)
		{
			return 100.0 - 50.0 * (Time - 1.0);
		}
		return 60.0 + 140.0 * (Time - 1.8);
	}

	// A root that walks 200 cm in 2 seconds, rocks back 3 cm on stopping, stands until 3 seconds and walks on for 2 seconds.
	double GetRockBackDistance(double Time)
	{
		if (Time <= 2.0)
		{
			return 100.0 * Time;
		}
		if (Time <= 2.2)
		{
			return 200.0 - 15.0 * (Time - 2.0);
		}
		if (Time <= 3.0)
		{
			return 197.0;
		}
		return 197.0 + 100.0 * (Time - 3.0);
	}

	// Samples a root that moves along the Y axis: one location and one distance from the start per sample.
	void SampleLine(TFunctionRef<double(double)> GetDistance, int32 NumSamples, double SamplesPerSecond, TArray<FVector>& OutLocations,
		TArray<double>& OutDistances)
	{
		OutLocations.SetNumUninitialized(NumSamples);
		OutDistances.SetNumUninitialized(NumSamples);
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			OutDistances[SampleIndex] = GetDistance(static_cast<double>(SampleIndex) / SamplesPerSecond);
			OutLocations[SampleIndex] = FVector(0.0, OutDistances[SampleIndex], 0.0);
		}
	}

	// A root that speeds up along a quarter circle of 200 cm radius, with its yaw along the path. The circle is placed so that
	// both coordinates change sign on the way, where a spline of clamped curve points leaves the line between its points.
	void MakeCurvedRoot(TArray<FVector>& OutLocations, TArray<FQuat>& OutRotations)
	{
		OutLocations.SetNumUninitialized(NumCurvedSamples);
		OutRotations.SetNumUninitialized(NumCurvedSamples);
		for (int32 SampleIndex = 0; SampleIndex < NumCurvedSamples; ++SampleIndex)
		{
			const double Alpha = static_cast<double>(SampleIndex) / 60.0;
			const double Angle = 0.5 * UE_DOUBLE_PI * (0.7 * Alpha + 0.3 * Alpha * Alpha);
			OutLocations[SampleIndex] = FVector(200.0 * (1.0 - FMath::Cos(Angle)) - 140.0, 200.0 * FMath::Sin(Angle) - 60.0, 0.0);
			OutRotations[SampleIndex] = FQuat(FVector::UpVector, -Angle);
		}
	}

	bool IsYawNear(double ActualYaw, double ExpectedYaw, double Tolerance)
	{
		return FMath::Abs(FMath::FindDeltaAngleDegrees(ActualYaw, ExpectedYaw)) <= Tolerance;
	}

	// Writes rail keys into a channel the way the generator base class does: linear keys on the nearest tick.
	void WriteLinearKeys(FMovieSceneFloatChannel& Channel, FFrameNumber FirstTick, FFrameRate TickResolution, TConstArrayView<double> Times,
		TConstArrayView<float> Positions)
	{
		Channel.Reset();
		for (int32 KeyIndex = 0; KeyIndex < Times.Num() && KeyIndex < Positions.Num(); ++KeyIndex)
		{
			Channel.AddLinearKey(FirstTick + (Times[KeyIndex] * TickResolution).RoundToFrame(), Positions[KeyIndex]);
		}
	}

	// The value the keys give at a time, by the linear interpolation the channel uses between two keys.
	double EvaluateKeys(TConstArrayView<double> Times, TConstArrayView<float> Positions, double Time)
	{
		if (Times.IsEmpty() || Times.Num() != Positions.Num())
		{
			return 0.0;
		}
		for (int32 KeyIndex = 1; KeyIndex < Times.Num(); ++KeyIndex)
		{
			if (Time <= Times[KeyIndex])
			{
				const double Alpha = FMath::Clamp((Time - Times[KeyIndex - 1]) / (Times[KeyIndex] - Times[KeyIndex - 1]), 0.0, 1.0);
				return FMath::Lerp(static_cast<double>(Positions[KeyIndex - 1]), static_cast<double>(Positions[KeyIndex]), Alpha);
			}
		}
		return Positions.Last();
	}

	// Reads rail keys through a channel on the frames of several display rates, section starts and tick resolutions. Reports the
	// first frame at which the rail is not as far along the path as the root, which moves evenly between two samples.
	void VerifyKeysFollowSamples(FAutomationTestBase& Test, const TCHAR* What, TConstArrayView<double> KeyTimes, TConstArrayView<float> KeyPositions,
		TConstArrayView<double> SampleDistances, double SampleSpacing, double SplineLength, double PeakSpeed)
	{
		const int32 LastSampleIndex = SampleDistances.Num() - 1;
		if (LastSampleIndex < 1)
		{
			Test.AddError(FString::Printf(TEXT("%s has no samples to follow"), What));
			return;
		}
		const FFrameRate TickResolutions[] = {FFrameRate(24000, 1), FFrameRate(60000, 1), FFrameRate(705600, 1), FFrameRate(1000, 1)};
		const FFrameRate DisplayRates[] = {FFrameRate(24, 1), FFrameRate(30, 1), FFrameRate(60, 1), FFrameRate(30000, 1001)};
		const int32 StartSeconds[] = {0, 7, -3};
		const double Duration = SampleSpacing * static_cast<double>(LastSampleIndex);
		FMovieSceneFloatChannel Channel;
		for (const FFrameRate& TickResolution : TickResolutions)
		{
			// A key sits on a whole tick, so the rail may be off by what the root travels in one tick at its highest speed.
			const double Tolerance = ExactDistanceTolerance + PeakSpeed / TickResolution.AsDecimal();
			for (const int32 StartSecond : StartSeconds)
			{
				const FFrameNumber FirstTick = TickResolution.AsFrameNumber(static_cast<double>(StartSecond));
				WriteLinearKeys(Channel, FirstTick, TickResolution, KeyTimes, KeyPositions);
				for (const FFrameRate& DisplayRate : DisplayRates)
				{
					const int32 NumFrames = FMath::FloorToInt32(Duration * DisplayRate.AsDecimal());
					for (int32 FrameIndex = 0; FrameIndex <= NumFrames; ++FrameIndex)
					{
						const FFrameNumber FrameTick = FirstTick + FFrameRate::TransformTime(FFrameTime(FrameIndex), DisplayRate, TickResolution).RoundToFrame();
						const double SampleTime = FMath::Clamp(TickResolution.AsSeconds(FFrameTime(FrameTick - FirstTick)) / SampleSpacing, 0.0,
							static_cast<double>(LastSampleIndex));
						const int32 SampleIndex = FMath::Clamp(FMath::FloorToInt32(SampleTime), 0, LastSampleIndex - 1);
						const double RootDistance = FMath::Lerp(SampleDistances[SampleIndex], SampleDistances[SampleIndex + 1],
							SampleTime - static_cast<double>(SampleIndex));
						float Fraction = -1.0f;
						Channel.Evaluate(FFrameTime(FrameTick), Fraction);
						if (!FMath::IsNearlyEqual(static_cast<double>(Fraction) * SplineLength, RootDistance, Tolerance))
						{
							Test.AddError(FString::Printf(
								TEXT("%s, frame %d at %.3f fps starting at %d s with %.0f ticks per second: the rail is %.4f cm along the path, the root %.4f cm"),
								What, FrameIndex, DisplayRate.AsDecimal(), StartSecond, TickResolution.AsDecimal(), Fraction * SplineLength, RootDistance));
							return;
						}
					}
				}
			}
		}
	}

	// Builds an animation in memory on the skeleton of the mesh, with one root key per given position at the given rate.
	// The root keeps one rotation when no rotations are given.
	UAnimSequence* MakeRootAnimation(USkeletalMesh& Mesh, FFrameRate FrameRate, TConstArrayView<FVector> RootPositions, TConstArrayView<FQuat> RootRotations)
	{
		UAnimSequence* Animation = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Animation->SetSkeleton(Mesh.GetSkeleton());
		TArray<FVector> Positions(RootPositions);
		TArray<FQuat> Rotations(RootRotations);
		TArray<FVector> Scales;
		if (Rotations.Num() != Positions.Num())
		{
			Rotations.Init(FQuat::Identity, Positions.Num());
		}
		Scales.Init(FVector::OneVector, Positions.Num());
		constexpr bool bShouldTransact = false;
		const FName RootBoneName = Mesh.GetRefSkeleton().GetBoneName(0);
		IAnimationDataController& Controller = Animation->GetController();
		Controller.OpenBracket(FText::FromString(TEXT("Building an imported trajectory test animation")), bShouldTransact);
		Controller.InitializeModel();
		Controller.UpdateWithSkeleton(Mesh.GetSkeleton(), bShouldTransact);
		Controller.SetFrameRate(FrameRate, bShouldTransact);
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

	// How far, in cm, the curve of a spline with clamped curve points through the transforms leaves the lines between them.
	// A cubic piece stays within a quarter of its larger end tangent of its line. bOutIsWithinTangentBound tells whether all do.
	double MeasureClampedCurveBulge(USplineComponent& ReferenceSpline, TConstArrayView<FTransform> Points, bool& bOutIsWithinTangentBound)
	{
		bOutIsWithinTangentBound = true;
		ReferenceSpline.ClearSplinePoints(false);
		for (int32 PointIndex = 0; PointIndex < Points.Num(); ++PointIndex)
		{
			ReferenceSpline.AddSplinePoint(Points[PointIndex].GetLocation(), ESplineCoordinateSpace::Local, false);
			ReferenceSpline.SetSplinePointType(PointIndex, ESplinePointType::CurveClamped, false);
		}
		ReferenceSpline.UpdateSpline();

		constexpr int32 NumStepsPerPiece = 20;
		double LargestBulge = 0.0;
		for (int32 PointIndex = 0; PointIndex + 1 < Points.Num(); ++PointIndex)
		{
			const FVector PieceStart = Points[PointIndex].GetLocation();
			const FVector PieceEnd = Points[PointIndex + 1].GetLocation();
			const double LargerTangent = FMath::Max(ReferenceSpline.GetLeaveTangentAtSplinePoint(PointIndex, ESplineCoordinateSpace::Local).Size(),
				ReferenceSpline.GetArriveTangentAtSplinePoint(PointIndex + 1, ESplineCoordinateSpace::Local).Size());
			double PieceBulge = 0.0;
			for (int32 StepIndex = 1; StepIndex < NumStepsPerPiece; ++StepIndex)
			{
				const float InputKey = static_cast<float>(PointIndex) + static_cast<float>(StepIndex) / static_cast<float>(NumStepsPerPiece);
				const FVector CurveLocation = ReferenceSpline.GetLocationAtSplineInputKey(InputKey, ESplineCoordinateSpace::Local);
				PieceBulge = FMath::Max(PieceBulge, static_cast<double>(FMath::PointDistToSegment(CurveLocation, PieceStart, PieceEnd)));
			}
			bOutIsWithinTangentBound &= PieceBulge <= 0.25 * LargerTangent + 1.0e-3;
			LargestBulge = FMath::Max(LargestBulge, PieceBulge);
		}
		return LargestBulge;
	}

	// The path a character has: both section ranges, the spline points and the rail keys.
	struct FImportedPathSnapshot
	{
		TRange<FFrameNumber> SectionRange;
		TRange<FFrameNumber> AttachRange;
		TArray<FVector> PointLocations;
		TArray<FFrameNumber> KeyTicks;
		TArray<float> KeyValues;
		bool bHasLinearPoints = false;

		bool operator==(const FImportedPathSnapshot& Other) const
		{
			if (SectionRange != Other.SectionRange || AttachRange != Other.AttachRange || PointLocations.Num() != Other.PointLocations.Num()
				|| KeyTicks != Other.KeyTicks || KeyValues != Other.KeyValues || bHasLinearPoints != Other.bHasLinearPoints)
			{
				return false;
			}
			for (int32 PointIndex = 0; PointIndex < PointLocations.Num(); ++PointIndex)
			{
				if (!PointLocations[PointIndex].Equals(Other.PointLocations[PointIndex], 1.0e-3))
				{
					return false;
				}
			}
			return true;
		}
	};

	// A character with a spline in a sequence of its own, with automatic generation switched off while the test runs.
	struct FImportedSequenceState
	{
		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		TArray<TStrongObjectPtr<UAnimSequence>> Animations;
		TStrongObjectPtr<USplineComponent> ReferenceSpline;
		bool bPreviousLiveUpdate = false;
		bool bLiveUpdateOverridden = false;
		bool bSuppressed = false;
		bool bRegistered = false;

		~FImportedSequenceState()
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
			ReferenceSpline.Reset(NewObject<USplineComponent>(GetTransientPackage(), NAME_None, RF_Transient));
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

		// The channel that keys the rail position over the generator section.
		const FMovieSceneFloatChannel* FindRailChannel() const
		{
			const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			const UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			const UMovieSceneFloatTrack* RailTrack = FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, Creation.SplineActorBinding, TEXT("CurrentPositionOnRail"));
			if (!RailTrack || !Section || !Section->HasStartFrame())
			{
				return nullptr;
			}
			const UMovieSceneFloatSection* RailSection = Cast<UMovieSceneFloatSection>(
				FAnimGenOfflineHelpers::FindActiveSectionAtFrame(RailTrack, Section->GetInclusiveStartFrame()));
			return RailSection ? RailSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0) : nullptr;
		}

		// The path the character has now.
		FImportedPathSnapshot TakeSnapshot() const
		{
			FImportedPathSnapshot Snapshot;
			const UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
			const UMovieScene3DAttachSection* AttachSection = Creation.AttachSection.Get();
			const AAnimGenOfflineSplineActor* Rail = Creation.SplineActor.Get();
			const UCineSplineComponent* Spline = Rail ? Rail->GetSplineComponent() : nullptr;
			if (!Section || !AttachSection || !Spline)
			{
				return Snapshot;
			}
			Snapshot.SectionRange = Section->GetRange();
			Snapshot.AttachRange = AttachSection->GetRange();
			const int32 NumSplinePoints = Spline->GetNumberOfSplinePoints();
			Snapshot.PointLocations.SetNumUninitialized(NumSplinePoints);
			Snapshot.bHasLinearPoints = NumSplinePoints > 0;
			for (int32 PointIndex = 0; PointIndex < NumSplinePoints; ++PointIndex)
			{
				Snapshot.PointLocations[PointIndex] = Spline->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::Local);
				Snapshot.bHasLinearPoints &= Spline->GetSplinePointType(PointIndex) == ESplinePointType::Linear;
			}
			const FMovieSceneFloatChannel* RailChannel = FindRailChannel();
			if (RailChannel)
			{
				const TArrayView<const FFrameNumber> Times = RailChannel->GetTimes();
				const TArrayView<const FMovieSceneFloatValue> Values = RailChannel->GetValues();
				Snapshot.KeyTicks.Append(Times.GetData(), Times.Num());
				Snapshot.KeyValues.Reserve(Values.Num());
				for (const FMovieSceneFloatValue& Value : Values)
				{
					Snapshot.KeyValues.Add(Value.Value);
				}
			}
			return Snapshot;
		}
	};
}

// 1. Sample roots on a line that stand and move, speed up, change speed slowly, turn on the spot, step back and rock back, and build rail keys from them.
// 2. Verify key counts and values, that left out keys stay within tolerance, and that the keys in a channel follow the root at several rates, starts and tick resolutions.
// 3. Verify spline points tie samples to their distances and a sample beside the line lies at its projection.
// 4. Verify a root that never moves and two samples get start and end keys, and every refused input gives its reason and no keys. No cleanup, all data is local.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineImportedTrajectoryRailKeysTest, "Animation.AnimGenOffline.Core.Trajectory.ImportedRailKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineImportedTrajectoryRailKeysTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::ImportedTrajectory;

	TArray<FVector> SampleLocations;
	TArray<double> SampleDistances;
	TArray<double> KeyTimes;
	TArray<float> KeyPositions;
	FString Error;

	// Stand, move, stand on a spline with two points: an ease would be 14.8 cm along the path after half a second, the root is at 0.
	{
		constexpr int32 NumSamples = 91;
		SampleLine(&GetStandMoveStandDistance, NumSamples, 30.0, SampleLocations, SampleDistances);
		const int32 PointSamples[] = {0, NumSamples - 1};
		const double PointDistances[] = {0.0, 200.0};
		if (TestTrue(TEXT("Stand, move, stand builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
				PointDistances, 200.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error))
			&& TestEqual(TEXT("A key where the root starts, sets off, arrives and ends, and no other"), KeyTimes.Num(), 4))
		{
			const double ExpectedTimes[] = {0.0, 1.0, 2.0, 3.0};
			const float ExpectedPositions[] = {0.0f, 0.0f, 1.0f, 1.0f};
			for (int32 KeyIndex = 0; KeyIndex < 4; ++KeyIndex)
			{
				TestNearlyEqual(TEXT("Key time"), KeyTimes[KeyIndex], ExpectedTimes[KeyIndex], 1.0e-9);
				TestEqual(TEXT("Key position"), KeyPositions[KeyIndex], ExpectedPositions[KeyIndex]);
			}
			VerifyKeysFollowSamples(*this, TEXT("Stand, move, stand"), KeyTimes, KeyPositions, SampleDistances, 1.0 / 30.0, 200.0, 200.0);
		}
	}

	// A root that speeds up, sampled at 24 per second: every sample needs its key, and the rail is on the root at every sample.
	{
		constexpr int32 NumSamples = 49;
		SampleLine(&GetSpeedingUpDistance, NumSamples, 24.0, SampleLocations, SampleDistances);
		const int32 PointSamples[] = {0, NumSamples - 1};
		const double PointDistances[] = {0.0, 400.0};
		if (TestTrue(TEXT("A root that speeds up builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
			PointDistances, 400.0, 1.0 / 24.0, KeyTimes, KeyPositions, Error)))
		{
			TestEqual(TEXT("A root that speeds up keeps a key per sample"), KeyTimes.Num(), NumSamples);
			TestNearlyEqual(TEXT("The last key is at the duration of the samples"), KeyTimes.Last(), 2.0, 1.0e-9);
			VerifyKeysFollowSamples(*this, TEXT("A root that speeds up"), KeyTimes, KeyPositions, SampleDistances, 1.0 / 24.0, 400.0, 400.0);

			// An ease is half way along the path at half the time. The root is a quarter of the way.
			TestNearlyEqual(TEXT("Rail position at half the time"), EvaluateKeys(KeyTimes, KeyPositions, 1.0) * 400.0, 100.0, ExactDistanceTolerance);
		}
	}

	// A slow change of speed leaves keys out, and every sample that lost its key stays within the tolerance.
	{
		constexpr int32 NumSamples = 241;
		SampleLine([](double Time) { return 100.0 * Time + 0.05 * Time * Time; }, NumSamples, 60.0, SampleLocations, SampleDistances);
		const int32 PointSamples[] = {0, NumSamples - 1};
		const double PointDistances[] = {0.0, SampleDistances.Last()};
		if (TestTrue(TEXT("A slow change of speed builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
			PointDistances, SampleDistances.Last(), 1.0 / 60.0, KeyTimes, KeyPositions, Error)))
		{
			TestTrue(TEXT("A slow change of speed needs fewer keys than samples"), KeyTimes.Num() >= 3 && KeyTimes.Num() < NumSamples / 2);
			for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
			{
				const double Distance = EvaluateKeys(KeyTimes, KeyPositions, static_cast<double>(SampleIndex) / 60.0) * SampleDistances.Last();
				if (!FMath::IsNearlyEqual(Distance, SampleDistances[SampleIndex], ExactDistanceTolerance))
				{
					AddError(FString::Printf(TEXT("Sample %d lost its key and is %.5f cm from the rail"), SampleIndex, Distance - SampleDistances[SampleIndex]));
					break;
				}
			}
		}
	}

	// Spline points tie samples to places on the spline: a sample that is a spline point lies at the distance of that point,
	// also where the spline is longer or shorter than the line between two samples, as a spline of curve points is.
	{
		constexpr int32 NumSamples = 61;
		SampleLine([](double Time) { return 100.0 * Time; }, NumSamples, 30.0, SampleLocations, SampleDistances);
		const int32 PointSamples[] = {0, 30, 60};
		const double PointDistances[] = {0.0, 150.0, 200.0};
		if (TestTrue(TEXT("Three spline points build rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
				PointDistances, 200.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error))
			&& TestEqual(TEXT("One key per spline point when the speed between them is constant"), KeyTimes.Num(), 3))
		{
			TestNearlyEqual(TEXT("The middle spline point is reached at the time of its sample"), KeyTimes[1], 1.0, 1.0e-9);
			TestNearlyEqual(TEXT("The middle sample lies at the distance of its spline point"), static_cast<double>(KeyPositions[1]) * 200.0, 150.0, ExactDistanceTolerance);
			TestNearlyEqual(TEXT("A sample halfway between two points lies halfway their stretch"), EvaluateKeys(KeyTimes, KeyPositions, 0.5) * 200.0, 75.0, ExactDistanceTolerance);
		}
	}

	// Samples 0 to 10 are one place, where the root turns on the spot and the spline has two points.
	{
		constexpr int32 NumSamples = 21;
		SampleLine([](double Time) { return 300.0 * FMath::Max(Time - 10.0 / 30.0, 0.0); }, NumSamples, 30.0, SampleLocations, SampleDistances);
		const int32 PointSamples[] = {0, 10, 20};
		const double PointDistances[] = {0.0, 0.0, 100.0};
		if (TestTrue(TEXT("A turn on the spot builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
				PointDistances, 100.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error))
			&& TestEqual(TEXT("A turn on the spot has a key where the root sets off"), KeyTimes.Num(), 3))
		{
			TestTrue(TEXT("The rail stays at the start while the root turns on the spot"), KeyPositions[0] == 0.0f && KeyPositions[1] == 0.0f && KeyPositions[2] == 1.0f);
			TestNearlyEqual(TEXT("The root sets off at the time of its sample"), KeyTimes[1], 10.0 / 30.0, 1.0e-9);
		}
	}

	// A root that steps back along its line: the point reduction keeps the two ends only, and the rail goes back with the root.
	// A rail that only ever moved forward would be at 71 cm when the root is at 100 cm.
	{
		constexpr int32 NumSamples = 85;
		SampleLine(&GetBackStepDistance, NumSamples, 30.0, SampleLocations, SampleDistances);
		const int32 PointSamples[] = {0, NumSamples - 1};
		const double PointDistances[] = {0.0, 200.0};
		if (TestTrue(TEXT("A back step builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
				PointDistances, 200.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error))
			&& TestEqual(TEXT("A back step has a key at its start, at both turns and at its end"), KeyTimes.Num(), 4))
		{
			const double ExpectedTimes[] = {0.0, 1.0, 1.8, 2.8};
			const double ExpectedDistances[] = {0.0, 100.0, 60.0, 200.0};
			for (int32 KeyIndex = 0; KeyIndex < 4; ++KeyIndex)
			{
				TestNearlyEqual(TEXT("Back step key time"), KeyTimes[KeyIndex], ExpectedTimes[KeyIndex], 1.0e-9);
				TestNearlyEqual(TEXT("Back step key distance"), static_cast<double>(KeyPositions[KeyIndex]) * 200.0, ExpectedDistances[KeyIndex], ExactDistanceTolerance);
			}
			VerifyKeysFollowSamples(*this, TEXT("A back step"), KeyTimes, KeyPositions, SampleDistances, 1.0 / 30.0, 200.0, 140.0);
		}
	}

	// A root that rocks back 3 cm on stopping and stands before it walks on: the rail rocks back and stands with it.
	{
		constexpr int32 NumSamples = 151;
		SampleLine(&GetRockBackDistance, NumSamples, 30.0, SampleLocations, SampleDistances);
		const int32 PointSamples[] = {0, NumSamples - 1};
		const double PointDistances[] = {0.0, 397.0};
		if (TestTrue(TEXT("A rock back builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
				PointDistances, 397.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error))
			&& TestEqual(TEXT("A rock back has a key at each change of speed"), KeyTimes.Num(), 5))
		{
			TestNearlyEqual(TEXT("The rail is at the far point when the root is"), EvaluateKeys(KeyTimes, KeyPositions, 2.0) * 397.0, 200.0, ExactDistanceTolerance);
			TestNearlyEqual(TEXT("The rail stands where the root stands"), EvaluateKeys(KeyTimes, KeyPositions, 2.6) * 397.0, 197.0, ExactDistanceTolerance);
			VerifyKeysFollowSamples(*this, TEXT("A rock back"), KeyTimes, KeyPositions, SampleDistances, 1.0 / 30.0, 397.0, 100.0);
		}
	}

	// A sample beside the line between two spline points lies where it projects onto that line: 30 cm along it here.
	// A share by traveled distance would put it at 30.6 cm.
	{
		const FVector BesideLocations[] = {FVector(0.0, 0.0, 0.0), FVector(8.0, 30.0, 0.0), FVector(0.0, 100.0, 0.0)};
		const int32 PointSamples[] = {0, 2};
		const double PointDistances[] = {0.0, 100.0};
		if (TestTrue(TEXT("A sample beside the line builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(BesideLocations, PointSamples,
			PointDistances, 100.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error)))
		{
			TestNearlyEqual(TEXT("A sample beside the line lies at its projection"), EvaluateKeys(KeyTimes, KeyPositions, 1.0 / 30.0) * 100.0, 30.0, ExactDistanceTolerance);
		}
	}

	// A root that never moves gives a spline without length, which gets the plain start to end keys.
	{
		SampleLocations.Init(FVector::ZeroVector, 31);
		const int32 PointSamples[] = {0, 30};
		const double PointDistances[] = {0.0, 0.0};
		if (TestTrue(TEXT("A root that never moves builds rail keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(SampleLocations, PointSamples,
			PointDistances, 0.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error)))
		{
			TestTrue(TEXT("A root that never moves has the start and the end key"), KeyTimes.Num() == 2 && KeyTimes[0] == 0.0
				&& FMath::IsNearlyEqual(KeyTimes[1], 1.0, 1.0e-9) && KeyPositions[0] == 0.0f && KeyPositions[1] == 1.0f);
		}
	}

	// Two samples are the shortest animation the generator takes. Input that is no path gives no keys and says why.
	{
		const FVector TwoLocations[] = {FVector(0.0, 0.0, 0.0), FVector(0.0, 10.0, 0.0)};
		const int32 TwoPointSamples[] = {0, 1};
		const double TwoPointDistances[] = {0.0, 10.0};
		TestTrue(TEXT("Two samples build two keys"), UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(TwoLocations, TwoPointSamples, TwoPointDistances,
				10.0, 1.0 / 30.0, KeyTimes, KeyPositions, Error)
			&& KeyTimes.Num() == 2 && KeyPositions[0] == 0.0f && KeyPositions[1] == 1.0f);

		const double NotANumber = FMath::Sqrt(-1.0);
		const FVector OneLocation[] = {FVector(0.0, 0.0, 0.0)};
		const int32 OnePointSample[] = {0};
		const double OnePointDistance[] = {0.0};
		const FVector ThreeLocations[] = {FVector(0.0, 0.0, 0.0), FVector(0.0, 10.0, 0.0), FVector(0.0, 20.0, 0.0)};
		const FVector BadLocations[] = {FVector(0.0, 0.0, 0.0), FVector(0.0, NotANumber, 0.0), FVector(0.0, 20.0, 0.0)};
		const int32 EndPointSamples[] = {0, 2};
		const double EndPointDistances[] = {0.0, 20.0};
		const int32 LatePointSamples[] = {1, 2};
		const int32 EarlyPointSamples[] = {0, 1};
		const int32 ReversedPointSamples[] = {0, 2, 1, 2};
		const int32 AllPointSamples[] = {0, 1, 2};
		const double FourPointDistances[] = {0.0, 5.0, 10.0, 20.0};
		const double ThreePointDistances[] = {0.0, 10.0, 20.0};
		const double DecreasingPointDistances[] = {0.0, 15.0, 10.0};
		const double OffsetPointDistances[] = {5.0, 15.0, 25.0};
		const double FlatPointDistances[] = {0.0, 0.0, 0.0};
		struct FRefusedCase
		{
			const TCHAR* What;
			const TCHAR* Reason;
			TConstArrayView<FVector> Locations;
			TConstArrayView<int32> PointSamples;
			TConstArrayView<double> PointDistances;
			double SplineLength;
			double SampleSpacing;
		};
		const FRefusedCase RefusedCases[] = {
			{TEXT("One sample"), TEXT("at least two root samples"), OneLocation, OnePointSample, OnePointDistance, 0.0, 1.0 / 30.0},
			{TEXT("A sample spacing of zero"), TEXT("a time between them"), ThreeLocations, EndPointSamples, EndPointDistances, 20.0, 0.0},
			{TEXT("Spline points without a distance each"), TEXT("with a distance for"), ThreeLocations, EndPointSamples, ThreePointDistances, 20.0, 1.0 / 30.0},
			{TEXT("Spline points that do not start at the first sample"), TEXT("from the first root sample"), ThreeLocations, LatePointSamples, EndPointDistances, 20.0, 1.0 / 30.0},
			{TEXT("Spline points that do not end at the last sample"), TEXT("from the first root sample"), ThreeLocations, EarlyPointSamples, EndPointDistances, 20.0, 1.0 / 30.0},
			{TEXT("Spline points out of order"), TEXT("does not follow"), ThreeLocations, ReversedPointSamples, FourPointDistances, 20.0, 1.0 / 30.0},
			{TEXT("A location that is not a number"), TEXT("not a number"), BadLocations, EndPointSamples, EndPointDistances, 20.0, 1.0 / 30.0},
			{TEXT("A spline without length under a root that travels"), TEXT("has no length while the root travels"), ThreeLocations, AllPointSamples, FlatPointDistances, 0.0, 1.0 / 30.0},
			{TEXT("Spline distances that go down"), TEXT("before the point it follows"), ThreeLocations, AllPointSamples, DecreasingPointDistances, 10.0, 1.0 / 30.0},
			{TEXT("A spline that is longer than the distance of its last point"), TEXT("closed loop"), ThreeLocations, AllPointSamples, ThreePointDistances, 34.1, 1.0 / 30.0},
			{TEXT("A first spline point that is not at the start"), TEXT("has to be at its start"), ThreeLocations, AllPointSamples, OffsetPointDistances, 25.0, 1.0 / 30.0},
			{TEXT("A spline length that is not a number"), TEXT("closed loop"), ThreeLocations, AllPointSamples, ThreePointDistances, NotANumber, 1.0 / 30.0}
		};
		for (const FRefusedCase& RefusedCase : RefusedCases)
		{
			KeyTimes.Init(1.0, 3);
			KeyPositions.Init(1.0f, 3);
			const bool bBuilt = UAnimGenOfflineImportedTrajectoryGenerator::BuildRailKeys(RefusedCase.Locations, RefusedCase.PointSamples, RefusedCase.PointDistances,
				RefusedCase.SplineLength, RefusedCase.SampleSpacing, KeyTimes, KeyPositions, Error);
			TestFalse(RefusedCase.What, bBuilt);
			TestTrue(FString::Printf(TEXT("%s says why: %s"), RefusedCase.What, *Error), Error.Contains(RefusedCase.Reason));
			TestTrue(FString::Printf(TEXT("%s leaves no keys"), RefusedCase.What), KeyTimes.IsEmpty() && KeyPositions.IsEmpty());
		}
	}
	return true;
}

// 1. Reduce a corner and verify the kept indices are its ends and the corner, and that asking for indices does not change what is kept.
// 2. Reduce a curve and verify the recorded indices, the same indices from the overload with direct tolerances, and every index without a reduction.
// 3. Reduce two samples and verify both are kept.
// 4. For each case verify every kept transform is the sample at its index. No cleanup, all data is local.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineImportedTrajectoryPointReductionTest, "Animation.AnimGenOffline.Core.Trajectory.ImportedPointReduction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineImportedTrajectoryPointReductionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::ImportedTrajectory;

	TArray<FTransform> Samples;
	TArray<FTransform> Reduced;
	TArray<int32> KeptIndices;

	// Compares a reduction with the indices it reports: every kept transform is the sample at its index.
	const auto VerifyKeptSamples = [this, &Samples, &Reduced, &KeptIndices](const TCHAR* What)
	{
		bool bMatches = Reduced.Num() == KeptIndices.Num();
		for (int32 PointIndex = 0; PointIndex < Reduced.Num() && bMatches; ++PointIndex)
		{
			bMatches = Samples.IsValidIndex(KeptIndices[PointIndex]) && (PointIndex == 0 || KeptIndices[PointIndex] > KeptIndices[PointIndex - 1])
				&& Reduced[PointIndex].GetLocation().Equals(Samples[KeptIndices[PointIndex]].GetLocation(), 1.0e-9)
				&& Reduced[PointIndex].GetRotation().Equals(Samples[KeptIndices[PointIndex]].GetRotation(), 1.0e-9);
		}
		TestTrue(FString::Printf(TEXT("%s: every kept transform is the sample at its index"), What), bMatches);
	};

	// A corner: 10 steps of 10 cm along Y, then 10 steps along X. The two ends and the corner are kept, as a hand calculation says.
	{
		Samples.Reset(21);
		for (int32 SampleIndex = 0; SampleIndex <= 10; ++SampleIndex)
		{
			Samples.Add(FTransform(FVector(0.0, 10.0 * static_cast<double>(SampleIndex), 0.0)));
		}
		for (int32 SampleIndex = 1; SampleIndex <= 10; ++SampleIndex)
		{
			Samples.Add(FTransform(FVector(10.0 * static_cast<double>(SampleIndex), 100.0, 0.0)));
		}
		Reduced = Samples;
		FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(Reduced, ReductionSettingsEnabled, &KeptIndices);
		const int32 ExpectedIndices[] = {0, 10, 20};
		TestTrue(TEXT("A corner keeps its ends and the corner"), KeptIndices == TArray<int32>(ExpectedIndices, UE_ARRAY_COUNT(ExpectedIndices)));
		VerifyKeptSamples(TEXT("A corner"));

		// The reduction keeps the same transforms when nobody asks for the indices.
		TArray<FTransform> ReducedAlone = Samples;
		FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(ReducedAlone, ReductionSettingsEnabled);
		TestTrue(TEXT("Asking for the indices does not change what is kept"), ReducedAlone.Num() == Reduced.Num()
			&& ReducedAlone.Num() == 3 && ReducedAlone[1].GetLocation().Equals(Reduced[1].GetLocation(), 1.0e-9));
	}

	// A quarter circle walked while speeding up, with the yaw along it. The kept indices are a recorded result of the reduction
	// with its default tolerances: every second or third sample where the root is slow, every sample where it is fast.
	{
		TArray<FVector> Locations;
		TArray<FQuat> Rotations;
		MakeCurvedRoot(Locations, Rotations);
		Samples.Reset(NumCurvedSamples);
		for (int32 SampleIndex = 0; SampleIndex < NumCurvedSamples; ++SampleIndex)
		{
			Samples.Add(FTransform(Rotations[SampleIndex], Locations[SampleIndex]));
		}
		Reduced = Samples;
		FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(Reduced, ReductionSettingsEnabled, &KeptIndices);
		const int32 ExpectedIndices[] = {0, 3, 5, 8, 10, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31, 33, 34, 36, 38, 40, 41, 43, 45, 47, 48, 50, 51, 52, 53, 54,
			55, 56, 57, 58, 59, 60};
		TestTrue(TEXT("A curve keeps the recorded samples"), KeptIndices == TArray<int32>(ExpectedIndices, UE_ARRAY_COUNT(ExpectedIndices)));
		VerifyKeptSamples(TEXT("A curve"));

		// The overload that takes the tolerances directly reports the same indices.
		FAnimGenOfflineSplineHelpers::FReductionSettings DirectSettings;
		DirectSettings.MaxPositionError = ReductionSettingsEnabled.MaxPositionError;
		DirectSettings.MaxRotationError = ReductionSettingsEnabled.MaxRotationError;
		TArray<int32> DirectIndices;
		TArray<FTransform> DirectReduced = Samples;
		FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(DirectReduced, DirectSettings, &DirectIndices);
		TestTrue(TEXT("Both overloads report the same indices"), DirectIndices == KeptIndices);

		// With the reduction switched off every sample is kept at its own index and stays as it was.
		FAnimGenOfflineReductionSettings NoReduction;
		NoReduction.bReduceSplinePoints = false;
		Reduced = Samples;
		FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(Reduced, NoReduction, &KeptIndices);
		TestTrue(TEXT("Without a reduction every sample is kept"), Reduced.Num() == NumCurvedSamples && KeptIndices.Num() == NumCurvedSamples
			&& KeptIndices[0] == 0 && KeptIndices.Last() == NumCurvedSamples - 1);
		VerifyKeptSamples(TEXT("No reduction"));
	}

	// Two samples are both kept.
	{
		Samples.Reset(2);
		Samples.Add(FTransform(FVector::ZeroVector));
		Samples.Add(FTransform(FVector(0.0, 10.0, 0.0)));
		Reduced = Samples;
		FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(Reduced, ReductionSettingsEnabled, &KeptIndices);
		TestTrue(TEXT("Two samples are both kept"), KeptIndices.Num() == 2 && KeptIndices[0] == 0 && KeptIndices[1] == 1);
		VerifyKeptSamples(TEXT("Two samples"));
	}
	return true;
}

// 1. Build seven root animations in memory and create a plugin character in its own sequence with a section that starts at 0.5 s.
// 2. Generate an imported trajectory from each, verify the section keeps its start and takes the duration, and that the spline is the reduced root samples as linear points near which a clamped curve stays.
// 3. Verify linear rail keys, then move the rail to its keys at every sample and display rate frame and verify mount location and yaw against the root.
// 4. Verify the timing values of each source, the speed of the long walk on its model frames, the length of the curve and the back step.
// 5. Cleanup closes the sequence, resets the undo history, unregisters the test generator, restores suppression and live update and releases the animations and the reference spline.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineImportedTrajectoryGenerateTest, "Animation.AnimGenOffline.Core.Trajectory.ImportedGenerate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineImportedTrajectoryGenerateTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::ImportedTrajectory;

	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
	if (!TestNotNull(TEXT("Plugin mesh loads"), Mesh) || !Mesh || !TestNotNull(TEXT("Plugin mesh has a skeleton"), Mesh->GetSkeleton()))
	{
		return false;
	}

	// Seven sources: stand, move, stand. Speeding up at 24 per second. No travel. One frame. A long walk at one speed.
	// A curve with the yaw along it. A back step on one line.
	const TSharedRef<FImportedSequenceState> State = MakeShared<FImportedSequenceState>();
	TArray<FVector> RootPositions;
	TArray<FQuat> RootRotations;
	TArray<double> RootDistances;
	SampleLine(&GetStandMoveStandDistance, 91, 30.0, RootPositions, RootDistances);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));
	SampleLine(&GetSpeedingUpDistance, 49, 24.0, RootPositions, RootDistances);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(24, 1), RootPositions, RootRotations));
	RootPositions.Init(FVector::ZeroVector, 31);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));
	RootPositions = {FVector::ZeroVector, FVector(0.0, 10.0, 0.0)};
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));
	SampleLine([](double Time) { return LongWalkSpeed * Time; }, NumLongWalkSamples, 30.0, RootPositions, RootDistances);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));
	MakeCurvedRoot(RootPositions, RootRotations);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));
	RootRotations.Reset();
	SampleLine(&GetBackStepDistance, 85, 30.0, RootPositions, RootDistances);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));

	if (!State->Initialize(*this, TEXT("LS_ImportedTrajectoryTiming")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			AAnimGenOfflineSplineActor* Rail = State->Creation.SplineActor.Get();
			USplineComponent* ReferenceSpline = State->ReferenceSpline.Get();
			const UMovieScene* MovieScene = State->Sequence->GetMovieScene();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			if (!TestNotNull(TEXT("Generator section exists"), Section) || !Section || !TestNotNull(TEXT("Rail exists"), Rail) || !Rail
				|| !TestNotNull(TEXT("Reference spline exists"), ReferenceSpline) || !ReferenceSpline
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

			// The section does not start at zero. The generator keeps the start and sets the duration.
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameNumber StartTick = TickResolution.AsFrameNumber(0.5);
			const FFrameRate DisplayRates[] = {FFrameRate(24, 1), FFrameRate(30, 1), FFrameRate(60, 1)};
			const FTransform RailToWorld = Spline->GetComponentTransform();
			const double RailYaw = RailToWorld.Rotator().Yaw;
			const double MaxPositionError = ReductionSettingsEnabled.MaxPositionError;
			TArray<FTransform> RootTransforms;
			TArray<FTransform> ReducedTransforms;
			TArray<int32> KeptIndices;
			TArray<FTransform> SampledTransforms;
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

				// Start and duration: the section starts where it started and lasts as long as the animation.
				TestTrue(TEXT("The section keeps its start"), Section->GetInclusiveStartFrame() == StartTick);
				TestTrue(TEXT("The section lasts as long as the animation"),
					(Section->GetExclusiveEndFrame() - StartTick).Value == TickResolution.AsFrameTime(Duration).FloorToFrame().Value);

				// Shape: the spline is the line through the reduced root samples, so every spline point is one of them with its
				// rotation, and every root sample is within the position error of the reduction of the line between its two points.
				ReducedTransforms = RootTransforms;
				FAnimGenOfflineSplineHelpers::ReduceTransformsLinear(ReducedTransforms, ReductionSettingsEnabled, &KeptIndices);
				const int32 NumSplinePoints = Spline->GetNumberOfSplinePoints();
				const int32 LastSampleIndex = RootTransforms.Num() - 1;
				if (!TestEqual(TEXT("The spline has one point per reduced root sample"), NumSplinePoints, ReducedTransforms.Num())
					|| !TestTrue(TEXT("The reduction reports an index per kept sample"), KeptIndices.Num() == NumSplinePoints && NumSplinePoints >= 2
						&& KeptIndices[0] == 0 && KeptIndices.Last() == LastSampleIndex))
				{
					continue;
				}
				bool bIsShapeKept = true;
				for (int32 PointIndex = 0; PointIndex < NumSplinePoints && bIsShapeKept; ++PointIndex)
				{
					bIsShapeKept = Spline->GetSplinePointType(PointIndex) == ESplinePointType::Linear
						&& Spline->GetLocationAtSplinePoint(PointIndex, ESplineCoordinateSpace::Local).Equals(ReducedTransforms[PointIndex].GetLocation(), 1.0e-3)
						&& Spline->GetPointRotationAtSplinePoint(PointIndex).Equals(ReducedTransforms[PointIndex].GetRotation(), 1.0e-4);
				}
				TestTrue(TEXT("Every spline point is its reduced root sample with its rotation, as a linear point"), bIsShapeKept);
				bool bIsRootOnPath = true;
				for (int32 PointIndex = 0; PointIndex + 1 < NumSplinePoints && bIsRootOnPath; ++PointIndex)
				{
					for (int32 SampleIndex = KeptIndices[PointIndex]; SampleIndex <= KeptIndices[PointIndex + 1] && SampleIndex <= LastSampleIndex && bIsRootOnPath; ++SampleIndex)
					{
						bIsRootOnPath = FMath::PointDistToSegment(RootTransforms[SampleIndex].GetLocation(), ReducedTransforms[PointIndex].GetLocation(),
							ReducedTransforms[PointIndex + 1].GetLocation()) <= MaxPositionError + 1.0e-3;
					}
				}
				TestTrue(TEXT("Every root sample is within the position error of the reduction of the path"), bIsRootOnPath);

				// The same points as clamped curve points draw a curve that leaves this path where a coordinate changes sign.
				// That curve is within a quarter of its end tangents of the path, and within half a cm for these sources.
				bool bIsWithinTangentBound = false;
				const double CurveBulge = MeasureClampedCurveBulge(*ReferenceSpline, ReducedTransforms, bIsWithinTangentBound);
				TestTrue(TEXT("A curve through the spline points stays within a quarter of its end tangents of the path"), bIsWithinTangentBound);
				if (AnimationIndex == CurvedSource)
				{
					AddInfo(FString::Printf(TEXT("A curve through the points of the curved source leaves the path by %.4f cm"), CurveBulge));
					TestTrue(TEXT("A curve through the points of the curved source leaves the path by less than half a cm"), CurveBulge < 0.5);
				}
				else
				{
					TestTrue(TEXT("A curve through the points of a source on one line is that line"), CurveBulge < 1.0e-2);
				}

				const FMovieSceneFloatChannel* RailChannel = State->FindRailChannel();
				if (!TestNotNull(TEXT("The rail position is keyed"), RailChannel) || !RailChannel || !TestTrue(TEXT("The rail has keys"), RailChannel->GetNumKeys() >= 2))
				{
					continue;
				}
				const TArrayView<const FMovieSceneFloatValue> KeyValues = RailChannel->GetValues();
				bool bAreKeysLinear = true;
				for (const FMovieSceneFloatValue& KeyValue : KeyValues)
				{
					bAreKeysLinear &= KeyValue.InterpMode == RCIM_Linear;
				}
				TestTrue(TEXT("The rail keys are linear"), bAreKeysLinear);
				TestTrue(TEXT("The rail keys span the section and are no more than one per sample"), RailChannel->GetTimes()[0] == StartTick
					&& RailChannel->GetTimes().Last() <= Section->GetExclusiveEndFrame() && RailChannel->GetNumKeys() <= RootTransforms.Num());

				// Timing, read where it counts: the rail is moved to its key value and the place of its mount is compared with
				// the sampled root, at the time of every sample. The mount is what the character is attached to.
				const double SplineLength = Spline->GetSplineLength();
				const double LocationTolerance = AnimationIndex == CurvedSource ? MaxPositionError + CurvedLocationMargin : StraightLocationTolerance;
				FVector PreviousMountLocation = FVector::ZeroVector;
				FVector PreviousRootLocation = FVector::ZeroVector;
				float Fraction = -1.0f;
				for (int32 SampleIndex = 0; SampleIndex <= LastSampleIndex; ++SampleIndex)
				{
					const FFrameNumber SampleTick = StartTick + ((static_cast<double>(SampleIndex) * SampleSpacing) * TickResolution).RoundToFrame();
					RailChannel->Evaluate(FFrameTime(SampleTick), Fraction);
					Rail->CurrentPositionOnRail = Fraction;
					RailActor->Tick(0.0f);
					const FVector MountLocation = Mount->GetComponentLocation();
					const FVector RootLocation = RailToWorld.TransformPosition(RootTransforms[SampleIndex].GetLocation());
					if (!MountLocation.Equals(RootLocation, LocationTolerance))
					{
						AddError(FString::Printf(TEXT("Source %d, sample %d: the character is at %s, the sampled root at %s"), AnimationIndex, SampleIndex,
							*MountLocation.ToString(), *RootLocation.ToString()));
						break;
					}
					if (SplineLength > 1.0 && !IsYawNear(Mount->GetComponentRotation().Yaw, RailYaw + RootTransforms[SampleIndex].Rotator().Yaw, FacingTolerance))
					{
						AddError(FString::Printf(TEXT("Source %d, sample %d: the character has a yaw of %.3f, the sampled root %.3f"), AnimationIndex, SampleIndex,
							Mount->GetComponentRotation().Yaw, FRotator::NormalizeAxis(RailYaw + RootTransforms[SampleIndex].Rotator().Yaw)));
						break;
					}

					// A walk at one speed moves the character at that speed from one sample to the next, on every one of them.
					if (AnimationIndex == LongWalkSource && SampleIndex > 0)
					{
						const double MountSpeed = FVector::Dist(MountLocation, PreviousMountLocation) / SampleSpacing;
						const double RootSpeed = FVector::Dist(RootLocation, PreviousRootLocation) / SampleSpacing;
						if (!FMath::IsNearlyEqual(MountSpeed, RootSpeed, 0.5) || !FMath::IsNearlyEqual(MountSpeed, LongWalkSpeed, 2.0))
						{
							AddError(FString::Printf(TEXT("Long walk, sample %d: the character moves at %.3f cm/s, the sampled root at %.3f cm/s"), SampleIndex,
								MountSpeed, RootSpeed));
							break;
						}
					}
					PreviousMountLocation = MountLocation;
					PreviousRootLocation = RootLocation;
				}

				// The same on the frames of each display rate, where the root is between two samples.
				for (const FFrameRate& DisplayRate : DisplayRates)
				{
					const int32 NumFrames = FMath::FloorToInt32(Duration * DisplayRate.AsDecimal());
					for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
					{
						const FFrameNumber FrameTick = StartTick + FFrameRate::TransformTime(FFrameTime(FrameIndex), DisplayRate, TickResolution).RoundToFrame();
						const double SampleTime = FMath::Clamp(TickResolution.AsSeconds(FFrameTime(FrameTick - StartTick)) / SampleSpacing, 0.0,
							static_cast<double>(LastSampleIndex));
						const int32 SampleIndex = FMath::Clamp(FMath::FloorToInt32(SampleTime), 0, LastSampleIndex - 1);
						const FVector RootLocation = RailToWorld.TransformPosition(FMath::Lerp(RootTransforms[SampleIndex].GetLocation(),
							RootTransforms[SampleIndex + 1].GetLocation(), SampleTime - static_cast<double>(SampleIndex)));
						RailChannel->Evaluate(FFrameTime(FrameTick), Fraction);
						Rail->CurrentPositionOnRail = Fraction;
						RailActor->Tick(0.0f);
						if (!Mount->GetComponentLocation().Equals(RootLocation, LocationTolerance))
						{
							AddError(FString::Printf(TEXT("Source %d, frame %d at %.0f fps: the character is at %s, the sampled root at %s"), AnimationIndex,
								FrameIndex, DisplayRate.AsDecimal(), *Mount->GetComponentLocation().ToString(), *RootLocation.ToString()));
							break;
						}
					}
				}

				// The numbers an ease gets wrong, against the positions the animations were built from.
				if (AnimationIndex == StandMoveStandSource)
				{
					TestNearlyEqual(TEXT("Stand, move, stand lasts 3 seconds"), Duration, 3.0, 1.0e-3);
					RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(0.5)), Fraction);
					TestNearlyEqual(TEXT("The character stands while the root stands (an ease is 14.8 cm on)"), static_cast<double>(Fraction) * SplineLength, 0.0, CompressionTolerance);
					RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(1.25)), Fraction);
					TestNearlyEqual(TEXT("The character moves at the speed of the root (an ease is 75.2 cm on)"), static_cast<double>(Fraction) * SplineLength, 50.0, CompressionTolerance);
					RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(2.5)), Fraction);
					TestNearlyEqual(TEXT("The character has arrived when the root has (an ease is 185.2 cm on)"), static_cast<double>(Fraction) * SplineLength, 200.0, CompressionTolerance);
				}
				else if (AnimationIndex == SpeedingUpSource)
				{
					TestNearlyEqual(TEXT("The source at 24 per second lasts 2 seconds"), Duration, 2.0, 1.0e-3);
					RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(0.5)), Fraction);
					TestNearlyEqual(TEXT("A quarter of the time is a sixteenth of the way (an ease is 62.5 cm on)"), static_cast<double>(Fraction) * SplineLength, 25.0, CompressionTolerance);
					RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(1.0)), Fraction);
					TestNearlyEqual(TEXT("Half the time is a quarter of the way (an ease is 200 cm on)"), static_cast<double>(Fraction) * SplineLength, 100.0, CompressionTolerance);
				}
				else if (AnimationIndex == NoTravelSource)
				{
					TestNearlyEqual(TEXT("A root that never moves keeps its duration"), Duration, 1.0, 1.0e-3);
					TestTrue(TEXT("A root that never moves gives a spline without length"), SplineLength < CompressionTolerance);
				}
				else if (AnimationIndex == OneFrameSource)
				{
					TestEqual(TEXT("An animation of one frame has two root samples"), RootTransforms.Num(), 2);
					TestEqual(TEXT("An animation of one frame has two rail keys"), RailChannel->GetNumKeys(), 2);
					TestNearlyEqual(TEXT("An animation of one frame lasts one frame"), Duration, 1.0 / 30.0, 1.0e-4);
				}
				else if (AnimationIndex == LongWalkSource)
				{
					// A generation reads the path by sampling the character on the frames of its model. Those samples are the root:
					// the same place and the same speed on every frame, also on the first and the last ones.
					TestNearlyEqual(TEXT("The long walk covers 14 m"), SplineLength, LongWalkSpeed * 10.0, CompressionTolerance);
					if (TestTrue(TEXT("The character is sampled along the long walk"),
							FAnimGenOfflineEditorHelpers::SampleTrajectory(*Sequencer, *Section, SampledTransforms, FFrameRate(30, 1)))
						&& TestEqual(TEXT("One sample per model frame of the long walk"), SampledTransforms.Num(), NumLongWalkSamples - 1))
					{
						const FVector FirstLocation = SampledTransforms[0].GetLocation();
						double PreviousDistance = 0.0;
						for (int32 FrameIndex = 1; FrameIndex < SampledTransforms.Num() && FrameIndex <= LastSampleIndex; ++FrameIndex)
						{
							const double Distance = FVector::Dist(SampledTransforms[FrameIndex].GetLocation(), FirstLocation);
							const double RootDistance = FVector::Dist(RootTransforms[FrameIndex].GetLocation(), RootTransforms[0].GetLocation());
							if (!FMath::IsNearlyEqual(Distance, RootDistance, StraightLocationTolerance)
								|| !FMath::IsNearlyEqual((Distance - PreviousDistance) / SampleSpacing, LongWalkSpeed, 2.0))
							{
								AddError(FString::Printf(TEXT("Long walk, model frame %d: the character is %.4f cm from its start at %.3f cm/s, the root %.4f cm"),
									FrameIndex, Distance, (Distance - PreviousDistance) / SampleSpacing, RootDistance));
								break;
							}
							PreviousDistance = Distance;
						}
					}
				}
				else if (AnimationIndex == CurvedSource)
				{
					TestNearlyEqual(TEXT("The curve lasts 2 seconds"), Duration, 2.0, 1.0e-3);
					TestTrue(TEXT("The curve keeps spline points along the turn and drops samples"), NumSplinePoints > 10 && NumSplinePoints < RootTransforms.Num());
					TestNearlyEqual(TEXT("The curve is as long as a quarter circle of 200 cm radius"), SplineLength, 0.5 * UE_DOUBLE_PI * 200.0, 1.0);
				}
				else if (AnimationIndex == BackStepSource)
				{
					// The rail goes back with the root: it is at 100 cm after a second and at 60 cm when the root turns forward again.
					TestEqual(TEXT("A back step on one line has two spline points"), NumSplinePoints, 2);
					RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(1.0)), Fraction);
					TestNearlyEqual(TEXT("The character is at the far point when the root is"), static_cast<double>(Fraction) * SplineLength, 100.0, CompressionTolerance);
					RailChannel->Evaluate(FFrameTime(StartTick + TickResolution.AsFrameNumber(1.8)), Fraction);
					TestNearlyEqual(TEXT("The character has stepped back with the root"), static_cast<double>(Fraction) * SplineLength, 60.0, CompressionTolerance);
				}
			}
			return true;
		}));
	return true;
}

// 1. Build a stand, move, stand animation and a curved animation in memory and create a plugin character in its own sequence.
// 2. Generate an imported trajectory from each in turn and snapshot both ranges, spline points and rail keys after each.
// 3. Verify the second path replaces the first, then undo and verify the first snapshot returns, and redo the second.
// 4. Cleanup closes the sequence, resets the undo history, unregisters the test generator, restores suppression and live update and releases the animations.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineImportedTrajectoryUndoTest, "Animation.AnimGenOffline.Core.Trajectory.ImportedUndoAndReplace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineImportedTrajectoryUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	using namespace UE::AnimGenOffline::Tests::ImportedTrajectory;

	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
	if (!TestNotNull(TEXT("Plugin mesh loads"), Mesh) || !Mesh || !TestNotNull(TEXT("Plugin mesh has a skeleton"), Mesh->GetSkeleton()))
	{
		return false;
	}

	// Two sources that differ in everything a path has: stand, move, stand on one line, and a curve of 2 seconds.
	const TSharedRef<FImportedSequenceState> State = MakeShared<FImportedSequenceState>();
	TArray<FVector> RootPositions;
	TArray<FQuat> RootRotations;
	TArray<double> RootDistances;
	SampleLine(&GetStandMoveStandDistance, 91, 30.0, RootPositions, RootDistances);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));
	MakeCurvedRoot(RootPositions, RootRotations);
	State->Animations.Emplace(MakeRootAnimation(*Mesh, FFrameRate(30, 1), RootPositions, RootRotations));

	if (!State->Initialize(*this, TEXT("LS_ImportedTrajectoryUndo")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			const UMovieScene* MovieScene = State->Sequence->GetMovieScene();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			if (!TestNotNull(TEXT("Generator section exists"), Section) || !Section || !TestNotNull(TEXT("Movie scene exists"), MovieScene) || !MovieScene
				|| !TestTrue(TEXT("Sequencer exists"), Sequencer.IsValid()) || !TestNotNull(TEXT("Editor exists"), GEditor) || !GEditor
				|| !TestEqual(TEXT("Both sources exist"), State->Animations.Num(), 2))
			{
				return true;
			}

			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			const FFrameNumber StartTick = TickResolution.AsFrameNumber(0.5);
			Section->SetRange(TRange<FFrameNumber>(StartTick, StartTick + TickResolution.AsFrameNumber(4.0)));
			FImportedPathSnapshot Snapshots[2];
			FText GenerateError;
			for (int32 AnimationIndex = 0; AnimationIndex < 2; ++AnimationIndex)
			{
				UAnimSequence* Animation = State->Animations[AnimationIndex].Get();
				if (!TestNotNull(TEXT("Source animation exists"), Animation) || !Animation)
				{
					return true;
				}
				UAnimGenOfflineImportedTrajectoryGenerator* Imported = NewObject<UAnimGenOfflineImportedTrajectoryGenerator>(Section, NAME_None, RF_Transactional);
				Imported->SetAnimSequence(TSoftObjectPtr<UAnimSequence>(Animation));
				Section->SetTrajectoryGenerator(Imported, false);
				if (!TestTrue(TEXT("The imported trajectory generates"), FAnimGenOfflineEditorHelpers::GenerateTrajectory(*Sequencer, *Section, nullptr, GenerateError)))
				{
					AddError(GenerateError.ToString());
					return true;
				}
				Snapshots[AnimationIndex] = State->TakeSnapshot();
			}

			// The first path is 3 seconds on one line, the second 2 seconds along a curve. Nothing of the first is left in the second.
			TestTrue(TEXT("The first path has two linear spline points and at least four rail keys"),
				Snapshots[0].PointLocations.Num() == 2 && Snapshots[0].bHasLinearPoints && Snapshots[0].KeyTicks.Num() >= 4);
			TestTrue(TEXT("The second path has the spline points of the curve only"),
				Snapshots[1].PointLocations.Num() > 10 && Snapshots[1].bHasLinearPoints && Snapshots[1].KeyTicks.Num() > 4);
			TestTrue(TEXT("The second path has its own duration"), Snapshots[1].SectionRange != Snapshots[0].SectionRange
				&& Snapshots[1].AttachRange == Snapshots[1].SectionRange && Snapshots[0].AttachRange == Snapshots[0].SectionRange);
			TestTrue(TEXT("The rail keys of the second path end with the section"), !Snapshots[1].KeyTicks.IsEmpty() && Snapshots[1].SectionRange.HasUpperBound()
				&& Snapshots[1].KeyTicks.Last() <= Snapshots[1].SectionRange.GetUpperBoundValue());

			// Undo brings the first path back whole, redo the second.
			if (TestTrue(TEXT("The imported trajectory can be undone"), GEditor->UndoTransaction()))
			{
				TestTrue(TEXT("Undo restores both ranges, every spline point and every rail key of the path before"), State->TakeSnapshot() == Snapshots[0]);
				if (TestTrue(TEXT("The imported trajectory can be redone"), GEditor->RedoTransaction()))
				{
					TestTrue(TEXT("Redo restores both ranges, every spline point and every rail key of the imported path"), State->TakeSnapshot() == Snapshots[1]);
				}
			}
			return true;
		}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
