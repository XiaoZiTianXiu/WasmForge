// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

/** Where a frame was read from. */
struct FTmvMediaFrameSourceInfo
{
	/** Full path of the image file the frame was read from, empty if the frame does not come from a file sequence. */
	FString Filename;
};
