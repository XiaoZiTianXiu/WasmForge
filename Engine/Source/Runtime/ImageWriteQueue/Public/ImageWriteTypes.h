// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ImageWriteTypes.generated.h"

enum class EImageFormat : int8;

UENUM()
enum class EDesiredImageFormat : uint8
{
	PNG,
	JPG,
	BMP,
	EXR,
};

IMAGEWRITEQUEUE_API EImageFormat ImageFormatFromDesired(EDesiredImageFormat In);