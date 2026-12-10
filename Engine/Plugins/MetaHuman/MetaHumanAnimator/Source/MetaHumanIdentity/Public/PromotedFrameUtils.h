// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "Containers/UnrealString.h"

#include "Math/Color.h"
#include "Math/IntPoint.h"

#include "PromotedFrameUtils.generated.h"

#define UE_API METAHUMANIDENTITY_API

enum class ETimecodeAlignment : uint8;

/**
 * Utility functions to generate data for promoted frame
 */

UCLASS(MinimalAPI)
class UPromotedFrameUtils
	: public UObject
{
	GENERATED_BODY()

public:

	/** Initialization function exposed for scripting - parses contour data config & updates footage frame */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Frame Initialization")
	static UE_API bool InitializeContourDataForFootageFrame(class UMetaHumanIdentityPose* InPose, class UMetaHumanIdentityFootageFrame* InFootageFrame);

	/** Assigns loaded texture from specified path to TArray of BGRA colors. Returns true if successfully read and assigned data */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Texture Retrieval")
	static UE_API bool GetPromotedFrameAsPixelArrayFromDisk(const FString& InImagePath, FIntPoint& OutImageSize, TArray<FColor>& OutLocalSamples);

	/** Uses image wrapper to determine image format and returns BGRA texture */
	static UE_API class UTexture2D* GetBGRATextureFromFile(const FString& InFilePath);

	/** Returns a depth texture, loaded from a file on disk specified in the path */
	static UE_API class UTexture2D* GetDepthTextureFromFile(const FString& InFilePath);

	/** A helper function to determine the full path to a frame, taking into account timecode alignment */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Texture Retrieval")
	static UE_API FString GetImagePathForFrame(const class UFootageCaptureData* InFootageCaptureData, const FString& InCamera, const int32 InFrameId, bool bInIsImageSequence, ETimecodeAlignment InAlignment);

	/** Converts a frame number used by identity into the corresponding frame number in the underlying image sequence.
		Accounts for the case where the media track in sequencer does not start at zero.
		@param InFrameId  Must be in the sequencer display rate. */
	static UE_API int32 IdentityFrameNumberToImageSequenceFrameNumber(const class UFootageCaptureData* InFootageCaptureData, const FString& InCamera, const int32 InFrameId, bool bInIsImageSequence, ETimecodeAlignment InAlignment);
};

#undef UE_API
