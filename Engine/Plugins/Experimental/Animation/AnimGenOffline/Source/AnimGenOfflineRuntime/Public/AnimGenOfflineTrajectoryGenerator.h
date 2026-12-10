// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "CineSplineComponent.h"
#include "AnimGenOfflineTrajectoryGenerator.generated.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

class USplineComponent;
class UMovieScene3DPathTrack;
class UCineSplineComponent;
struct FMovieSceneChannelProxyData;
class UMovieScene3DTransformTrack;
class UMovieScene3DTransformSection;
class UAnimGenOfflineGeneratorSection;
class UMovieScene3DAttachSection;

// What direction should the generated trajectory point to?
// Forward is the motion axis. Left/Right and the diagonals are relative to it.
UENUM()
enum class EAnimGenOfflineTrajectoryDirection
{
	// The trajectory points forward.
	Forward,

	// The trajectory points backwards.
	Backward,

	// The trajectory points to the left.
	Left,

	// The trajectory points to the right.
	Right,

	// The trajectory points forward and to the left.
	ForwardLeft,

	// The trajectory points forward and to the right.
	ForwardRight,

	// The trajectory points backward and to the left.
	BackwardLeft,

	// The trajectory points backward and to the right.
	BackwardRight
};

USTRUCT()
struct FAnimGenOfflineReductionSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "")
	bool bReduceSplinePoints = false;

	UPROPERTY(EditAnywhere, Category = "", meta = (ClampMin="0.00001", Units="cm"))
	double MaxPositionError = 0.1;

	UPROPERTY(EditAnywhere, Category = "", meta = (ClampMin="0.00001", ClampMax="360", Units="degrees"))
	double MaxRotationError = 0.1;
};

namespace UE::AnimGenOffline
{
	extern UE_API const FAnimGenOfflineReductionSettings ReductionSettingsEnabled;
}

struct FAnimGenOfflineTrajectoryKey
{
	double TimeInSeconds = 0.0;
	FVector Position = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
};

// Which two of speed, distance and duration a trajectory is given. The third follows from them.
UENUM()
enum class EAnimGenOfflineTrajectoryMode : uint8
{
	// The speed and a duration are given. The distance follows and the section is resized to the duration.
	Duration UMETA(DisplayName = "Speed And Duration"),

	// The speed and a distance are given. The duration follows and the section is resized to it.
	Distance UMETA(DisplayName = "Speed And Distance"),

	// The speed is given and the section keeps its length. The distance follows.
	SectionLength UMETA(DisplayName = "Speed And Section Length"),

	// A distance and a duration are given. The speed follows and the section is resized to the duration.
	DistanceAndDuration UMETA(DisplayName = "Distance And Duration"),

	// A distance is given and the section keeps its length. The speed follows.
	DistanceAndSectionLength UMETA(DisplayName = "Distance And Section Length")
};

UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced, MinimalAPI)
class UAnimGenOfflineTrajectoryGenerator : public UObject
{
	GENERATED_BODY()

public:
	UE_API virtual bool GenerateTrajectorySpline(UMovieScene* MovieScene,
	                                             UCineSplineComponent& SplineComponent,
	                                             UAnimGenOfflineGeneratorSection& GeneratorSection,
	                                             UMovieScene3DAttachSection& AttachSection);
	UE_API virtual bool IsReadyToGenerateTrajectory() const;

	// Checks the settings against the limits a trajectory has, for a section of the given duration, before anything changes.
	// Returns false with the reason when a limit is passed. The base class has no limits.
	UE_API virtual bool CheckLimits(double SectionDurationSeconds, FString& OutReason) const;

protected:
	UE_API static UMovieScene3DTransformSection* CreateTransformSection(const TRange<FFrameNumber>& Range,
	                                                                    UMovieScene3DTransformTrack& TransformTrack);
	UE_API static FFrameNumber SecondsToFrame(const UMovieScene* MovieScene, double TimeSeconds);
	UE_API static void ClearKeyFrames(UMovieScene3DTransformTrack& TransformTrack);

	UE_API static void CreateKeyFrame(const FFrameNumber& FrameNumber,
	                                  TArrayView<FMovieSceneDoubleChannel*> Channels,
	                                  FVector Position,
	                                  double Roll,
	                                  double Pitch,
	                                  double Yaw);

	UE_API static UMovieScene3DTransformSection* CreateTrajectoryKeyframes(const UMovieScene* MovieScene,
	                                                                       UMovieScene3DTransformTrack& TransformTrack,
	                                                                       const TArray<FAnimGenOfflineTrajectoryKey>& RootTransformKeys,
	                                                                       const TRange<FFrameNumber>& SectionRange,
	                                                                       bool bAutoDeleteExistingTransformSection);

	UE_API static void CreateTrajectorySpline(UCineSplineComponent& SplineComponent,
	                                          const TArray<FTransform>& SampledRootTransforms,
	                                          ESplinePointType::Type PointType = ESplinePointType::CurveClamped);

	UE_API static bool CreateSplineOffsetKeyframes(UMovieScene* MovieScene,
	                                               const TRange<FFrameNumber> Range,
	                                               const UCineSplineComponent& SplineComponent);

	// Keys the rail position over time for a speed that changes along the spline. Positions run from 0 at the start of
	// the spline to 1 at its end by distance, one per entry of TimesInSeconds, which count from the start of Range.
	UE_API static bool CreateSplinePositionKeyframes(UMovieScene* MovieScene,
	                                                 const TRange<FFrameNumber> Range,
	                                                 const UCineSplineComponent& SplineComponent,
	                                                 TConstArrayView<double> TimesInSeconds,
	                                                 TConstArrayView<float> Positions);

	// Keys the yaw the rail adds to the facing of its path, with linear keys. TimesInSeconds count from the start of Range.
	// Without keys it removes the keys of an earlier generation, and their track when nothing else is on it.
	UE_API static bool CreateFacingOffsetKeyframes(UMovieScene* MovieScene,
	                                               const TRange<FFrameNumber> Range,
	                                               const UCineSplineComponent& SplineComponent,
	                                               TConstArrayView<double> TimesInSeconds,
	                                               TConstArrayView<float> YawOffsets);
};

#undef UE_API
