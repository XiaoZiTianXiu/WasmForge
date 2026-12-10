// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IImageWrapper.h"

#include "ToolsetImage.generated.h"

#define UE_API TOOLSETREGISTRY_API

/// The standard image format that toolsets should return.
USTRUCT(BlueprintType, MinimalAPI)
struct FToolsetImage
{
	GENERATED_BODY()
public:
	/// The format the image is encoded in.
	UPROPERTY(BlueprintReadOnly, Category = "Image")
	FString MimeType;

	/// The image data encoded as a base64 string.
	UPROPERTY(BlueprintReadOnly, Category = "Image")
	FString Data;

	/// World-space camera position at capture time.
	/// Present in camera-rendered images (RenderLevelActors, RenderLevelPOVs).
	UPROPERTY(BlueprintReadOnly, Category = "Image")
	TOptional<FVector> CameraPosition;

	/// Camera rotation at capture time.
	/// Present in camera-rendered images (RenderLevelActors, RenderLevelPOVs).
	UPROPERTY(BlueprintReadOnly, Category = "Image")
	TOptional<FRotator> CameraRotation;

	/// Horizontal field of view in degrees at capture time.
	/// Present for camera-captured images; absent for procedurally generated images
	/// and asset thumbnails (which use ThumbnailTools::RenderThumbnail with no exposed FOV).
	UPROPERTY(BlueprintReadOnly, Category = "Image")
	TOptional<float> FOVDegrees;

	/// Optional short identifier for the image. Producers that group images into
	/// labelled sets (manifests, pair indices, named slots) can populate this so
	/// downstream code or models can refer to a specific image by name.
	UPROPERTY(BlueprintReadOnly, Category = "Image")
	TOptional<FString> Label;

	/// Populates the ToolsetImage based on a raw color image.
	/// Format controls the channel layout of Bitmap in memory (default BGRA matches FColor on LE).
	UE_DEPRECATED(5.9, "Use SetFromImageView instead")
	UE_API bool SetFromBitmap(const TArray<FColor>& Bitmap, FIntPoint Dimensions,
		ERGBFormat Format = ERGBFormat::BGRA);

	/// Populates the ToolsetImage from a file saved on disk.
	UE_API bool SetFromFile(const FString& Path);

	/// Populates from FImageView, a wrapper around various image types.
	UE_API bool SetFromImageView(const FImageView& Image, bool bForceOpaque = false);
};

#undef UE_API