// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"
#include "MetaHumanCaptureSource.h" // EMetaHumanCaptureDepthPrecisionType / EMetaHumanCaptureDepthResolutionType

#include "MetaHumanDepthGeneratorTypes.generated.h"

/**
 * Optional tuning for GenerateFootageDepth. Pass {} or a default-constructed object and omitted fields
 * retain the defaults documented below. Never substitute 0 for an omitted numeric field.
 */
USTRUCT(BlueprintType)
struct FMetaHumanDepthGenerationOptions
{
	GENERATED_BODY()

	/** Minimum valid capture distance in cm. Default: 10.0 cm. Must be finite, greater than 0, and no more than 200. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	float MinDistanceCm = 10.0f;

	/** Maximum valid capture distance in cm. Default: 25.0 cm. Must be finite, greater than MinDistanceCm, and no more than 200. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	float MaxDistanceCm = 25.0f;

	/**
	 * How finely depth values are quantized, independent of image resolution. Default: Eightieth. Leave
	 * it at the default unless the user explicitly requests full-precision depth.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	EMetaHumanCaptureDepthPrecisionType DepthPrecision = EMetaHumanCaptureDepthPrecisionType::Eightieth;

	/**
	 * Pixel dimensions of generated frames, independent of value precision. Default: Full. Leave it at
	 * the default unless the user explicitly requests a smaller or faster result.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	EMetaHumanCaptureDepthResolutionType DepthResolution = EMetaHumanCaptureDepthResolutionType::Full;

	/** Compress generated depth files. Default: true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	bool bCompressDepthFiles = true;

	/**
	 * When the depth frames are written inside the project's content folder, put them in a GeneratedDepthData
	 * subfolder that the editor does not auto-import. Default: true. Leave it at the default; turning it off makes
	 * the editor offer to import every frame as a texture.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	bool bExcludeDepthFilesFromImport = true;

	/**
	 * Save what this call created - the depth image-sequence asset, the depth calibration asset with the depth
	 * lens file it created - and the capture it repointed; nothing else is saved. Default: true. If saving fails
	 * the call still succeeds with bAssetsSaved false and a warning is logged; do not retry, save them from the
	 * editor.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	bool bSaveAssets = true;

	/**
	 * Name for the generated depth image-sequence asset, for example Depth_Cap01. Name only: no slashes,
	 * dots, or extension. Default: empty, derive from the footage asset. Names are made unique
	 * automatically; the result path is authoritative.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	FString DepthAssetName;

	/**
	 * UE content/package folder for the generated asset, for example /Game/Footage. This is not a
	 * filesystem path. It must be a writable project or plugin content folder. Default: empty, derive beside the
	 * footage asset.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	FString DepthAssetPackagePath;

	/**
	 * Absolute filesystem directory for generated depth EXR frames, for example D:/Captures/Cap01/Depth.
	 * This is not a /Game content path. Default: empty, derive beside the capture asset on disk. If the directory
	 * already exists a numbered sibling is used instead, and a subfolder may be added, so frames may not land
	 * exactly here - the result's DepthFrameDirectory is authoritative. Moving referenced frames afterward
	 * breaks the asset.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Depth")
	FString DepthFrameOutputDirectory;
};

/** Success payload for GenerateFootageDepth; see the function's return contract for Error-before-Value handling. */
USTRUCT(BlueprintType)
struct FMetaHumanDepthGenerationResult
{
	GENERATED_BODY()

	/**
	 * Soft object path of the generated depth image-sequence asset. It is referenced by both camera slots,
	 * which is the intended stereo mirroring. Default: empty.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	FSoftObjectPath DepthImageSequenceAssetPath = FSoftObjectPath();

	/** Soft object path of the generated depth calibration asset now referenced by CaptureData. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	FSoftObjectPath DepthCameraCalibrationAssetPath = FSoftObjectPath();

	/**
	 * Soft object path of the calibration asset previously referenced by CaptureData. It remains on disk,
	 * but CaptureData now references the generated calibration instead. Empty when the capture referenced no
	 * calibration before this call. Default: empty.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	FSoftObjectPath PreviousCameraCalibrationAssetPath = FSoftObjectPath();

	/** Soft object path of the calibration the depth was generated from: the one passed in, or the capture's own. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	FSoftObjectPath SourceCameraCalibrationAssetPath = FSoftObjectPath();

	/** Filesystem directory containing generated depth frames. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	FString DepthFrameDirectory;

	/** Number of generated depth frames. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	int32 DepthFrameCount = 0;

	/**
	 * Whether the created assets and the capture were saved. False when Options.bSaveAssets was false or the save
	 * failed: the depth frames are on disk and the assets exist in the editor with the capture repointed, but the
	 * assets and the capture are not (or not all) saved - tell the user the change is unsaved.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Depth")
	bool bAssetsSaved = false;
};
