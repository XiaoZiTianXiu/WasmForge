// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API CAPTUREDATACORE_API

/** Image Sequence information struct. */
struct FImageSequenceInfo
{
	/** Image file names */
	TArray<FString> ImageFiles;

	/** Image resolution */
	FIntVector2 Dimensions = FIntVector2(0, 0);

	/** Number of images */
	int32 NumImages = 0;

	/** Image format */
	FString Format;
};

/** Utility functions for getting information about image sequences. */
class FImageSequenceUtils
{
public:
	/** Get image sequence path and list of files from image media source asset. */
	static UE_API bool GetImageSequencePathAndFilesFromAsset(const class UImgMediaSource* InImgSequence, FString& OutFullSequencePath, TArray<FString>& OutImageFiles);

	/** Get list of image file paths from the image sequence path. */
	static UE_API bool GetImageSequenceFilesFromPath(const FString& InFullSequencePath, TArray<FString>& OutImageFiles, bool bInSort = true);

	/** Get image sequence info (e.g. dimensions, number of images) from image media source asset. */
	static UE_API bool GetImageSequenceInfoFromAsset(const class UImgMediaSource* InImgSequence, FIntVector2& OutDimensions, int32& OutNumImages);

	/** Get image sequence info (e.g. dimensions, number of images, format) from image media source asset. */
	static UE_API bool GetImageSequenceInfoFromAsset(const class UImgMediaSource* InImgSequence, FImageSequenceInfo& OutInfo);

	/** Get image sequence info (e.g. dimensions, number of images) from image sequence path. */
	static UE_API bool GetImageSequenceInfoFromPath(const FString& InFullSequencePath, FIntVector2& OutDimensions, int32& OutNumImages);

	/** Get image sequence info (e.g. dimensions, number of images, format) from image sequence path. */
	static UE_API bool GetImageSequenceInfoFromPath(const FString& InFullSequencePath, FImageSequenceInfo& OutInfo);

	/** Returns if the image sequence is valid */
	static UE_API bool IsImageSequenceValid(const class UImgMediaSource* InImgSequence);
};

#undef UE_API
