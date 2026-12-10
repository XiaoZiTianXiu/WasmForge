// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreTypes.h"
#include "ImageCore.h"

/**
 * Use this struct to get mip images and other metadata about the image.
 */
struct FDecompressedImageOutput
{
	FMipMapImage MipMapImage;

	/** Meta data */
	FString ApplicationVendor;
	FString ApplicationName;
	FString ApplicationVersion;
};