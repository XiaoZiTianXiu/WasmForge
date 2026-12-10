// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "ImageCore.h"

namespace UE::Doodle
{

/** Image clipboard for platforms. */
struct FGenericDoodleClipboard
{
	/** Whether this platform can copy an image to the clipboard. */
	static bool SupportsImages()
	{
		return false;
	}

	/** Copies the image to the OS clipboard, even when the in-process clipboard is on. Returns false if the copy failed or the platform has no support. */
	static bool CopyImage(FImageView InImageView)
	{
		return false;
	}
};

} // UE::Doodle
