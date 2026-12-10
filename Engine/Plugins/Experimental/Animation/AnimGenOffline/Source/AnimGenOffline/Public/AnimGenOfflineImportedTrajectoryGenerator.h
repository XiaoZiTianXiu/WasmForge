// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineTrajectoryGenerator.h"
#include "AnimGenOfflineImportedTrajectoryGenerator.generated.h"

#define UE_API ANIMGENOFFLINE_API

class UAnimSequence;

UCLASS(MinimalAPI, DisplayName="Imported Trajectory")
class UAnimGenOfflineImportedTrajectoryGenerator final : public UAnimGenOfflineTrajectoryGenerator
{
	GENERATED_BODY()

public:
	//~ Begin UAnimGenOfflineTrajectoryGenerator overrides.
	UE_API virtual bool GenerateTrajectorySpline(UMovieScene* MovieScene,
	                                             UCineSplineComponent& SplineComponent,
	                                             UAnimGenOfflineGeneratorSection& GeneratorSection,
	                                             UMovieScene3DAttachSection& AttachSection) override;
	virtual bool IsReadyToGenerateTrajectory() const override;
	//~ End UAnimGenOfflineTrajectoryGenerator overrides.

	UE_API void SetAnimSequence(const TSoftObjectPtr<UAnimSequence>& InAnimSequence);

	UE_API TSoftObjectPtr<UAnimSequence>& GetAnimSequence();

	UE_API static bool SampleRootTransforms(const UAnimSequence& SourceAnimSequence,
	                                        TArray<FTransform>& OutTransforms,
	                                        double MaxDuration,
	                                        double& OutSampleSpacing,
	                                        double& OutDuration);

	// Builds the rail position keys that put the character where the sampled root is at the time of each sample.
	// Times count from the first sample, positions are fractions of SplineLength. Returns false with the reason when it cannot.
	UE_API static bool BuildRailKeys(TConstArrayView<FVector> SampleLocations,
	                                 TConstArrayView<int32> SplinePointSampleIndices,
	                                 TConstArrayView<double> SplinePointDistances,
	                                 double SplineLength,
	                                 double SampleSpacing,
	                                 TArray<double>& OutTimesInSeconds,
	                                 TArray<float>& OutPositions,
	                                 FString& OutError);

	// Makes one spline point of every run of kept root samples that lie at one place, so the rail gives one rotation at every
	// place. The point of a run is tied to its first sample, and to the last sample of all when the run ends the path.
	UE_API static void MergeSplinePointsAtOnePlace(TArray<FTransform>& InOutSplinePoints, TArray<int32>& InOutSampleIndices, int32 NumSamples);

	// The yaw the rail has to add at the time of each root sample so the character has the yaw of that sample, unwound from
	// sample to sample. OutOffsets is empty when no sample needs more than twice Tolerance, in degrees.
	UE_API static void CalcFacingOffsets(TConstArrayView<double> SampleYaws,
	                                     TConstArrayView<double> RailYaws,
	                                     double Tolerance,
	                                     TArray<double>& OutOffsets);

private:
	// The animation sequence to extract the trajectory from. This is extracted from the root node.
	UPROPERTY(EditAnywhere, Category="")
	TSoftObjectPtr<UAnimSequence> AnimSequence;

	// Spline point reduction settings.
	UPROPERTY(EditAnywhere, Category = "")
	FAnimGenOfflineReductionSettings ReductionSettings = UE::AnimGenOffline::ReductionSettingsEnabled;
};

#undef UE_API
