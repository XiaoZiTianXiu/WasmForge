// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "UObject/SoftObjectPath.h"

#include "Templates/ValueOrError.h"

#include "MetaHumanAreaOfInterest.h"

#include "MetaHumanCalibrationGeneratorOptions.generated.h"

#define UE_API METAHUMANCALIBRATIONGENERATOR_API

/** Options that will used as part of the camera calibration process */
UCLASS(MinimalAPI, BlueprintType, Blueprintable)
class UMetaHumanCalibrationGeneratorOptions
	: public UObject
{
public:

	static constexpr float DefaultSharpnessThreshold = 5.0f;

	GENERATED_BODY()

	/** Name of the Camera Calibration asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Options", meta = (ContentDir))
	FString AssetName = TEXT("CC_Calibration");

	/** Content Browser path where the Lens Files and Camera Calibration assets will be created. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Options", meta = (ContentDir))
	FDirectoryPath PackagePath;

	/** Automatically save created assets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Options")
	bool bAutoSaveAssets = true;

	/** Frames selected for the calibration process */
	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Options")
	TArray<int32> SelectedFrames;

	/** Rate at which the camera calibration process will sample frames.
	* 
	* Example: 30 will use every 30th frame.
	* 
	* Note: Low sample rates will take longer for processing to complete.
	*/
	UE_DEPRECATED(5.7, "SampleRate is deprecated. Use automatic frame selection to obtain the list of frames.")
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "SampleRate is deprecated. Use automatic frame selection to obtain the list of frames."))
	int32 SampleRate_DEPRECATED = 30;

	/** The width of the chessboard used to record the calibration footage. */
	UE_DEPRECATED(5.7, "Board Pattern Width is deprecated. Use UMetaHumanCalibrationGeneratorConfig object.")
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Board Pattern Width is deprecated. Use UMetaHumanCalibrationGeneratorConfig object."))
	int32 BoardPatternWidth_DEPRECATED = 10;

	/** The width of the chessboard used to record the calibration footage. */
	UE_DEPRECATED(5.7, "Board Pattern Height is deprecated. Use UMetaHumanCalibrationGeneratorConfig object.")
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Board Pattern Height is deprecated. Use UMetaHumanCalibrationGeneratorConfig object."))
	int32 BoardPatternHeight_DEPRECATED = 15;

	/** The square size of the chessboard used to record the calibration footage. */
	UE_DEPRECATED(5.7, "Board Square Size is deprecated. Use UMetaHumanCalibrationGeneratorConfig object.")
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Board Square Size is deprecated. Use UMetaHumanCalibrationGeneratorConfig object."))
	float BoardSquareSize_DEPRECATED = 0.75f;

	/**
	 * How much edge blur a frame may have before it is rejected, as a percentage of one
	 * chessboard square's width on screen.
	 *
	 * The board's black-to-white edges are never perfectly crisp - they fade across a few
	 * pixels. This is that fade width, measured relative to square size so the same value
	 * works at any resolution.
	 *
	 * Example: if a square measures 75 pixels across, 8% rejects any frame whose edges
	 * fade over more than 6 pixels.
	 *
	 * Lower is stricter and only lets very sharp frames through. Higher is more permissive.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Options",
		meta = (ClampMin = "0.1", ClampMax = "50.0", UIMin = "1.0", UIMax = "25.0", Units = "Percent"))
	float MaximumEdgeBlurPercent = 8.0f;

	/**
	 * Legacy pixel-based sharpness threshold. Use MaximumEdgeBlurPercent instead.
	 */
	UE_DEPRECATED(6.0, "SharpnessThreshold is deprecated. Use MaximumEdgeBlurPercent.")
	UPROPERTY(BlueprintReadWrite, BlueprintGetter = GetSharpnessThreshold, BlueprintSetter = SetSharpnessThreshold, Category = "Options",
			  meta = (DeprecatedProperty, DeprecationMessage = "SharpnessThreshold is deprecated. Use MaximumEdgeBlurPercent."))
	float SharpnessThreshold_DEPRECATED = DefaultSharpnessThreshold;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Options")
	TArray<FMetaHumanAreaOfInterest> AreaOfInterestsForCameras;

	/**
	 * MaximumEdgeBlurPercent expressed as the plain fraction the pattern detector compares against.
	 * Single conversion point so no caller has to remember the percent-to-fraction division.
	 */
	UE_API float GetMaximumEdgeBlurRatio() const;

	UE_API TValueOrError<void, FString> CheckOptionsValidity() const;

	UE_API TOptional<float> GetLegacySharpnessThresholdPixels() const;

private:

	UFUNCTION(BlueprintCallable, Category = "Options")
	void SetSelectedFrames(TArray<int32> InSelectedFrames);

	UFUNCTION()
	bool IsSelectedFramesEmpty() const;

	UFUNCTION(BlueprintGetter)
	float GetSharpnessThreshold() const;

	UFUNCTION(BlueprintSetter)
	void SetSharpnessThreshold(float InSharpnessThreshold);
};

#undef UE_API
