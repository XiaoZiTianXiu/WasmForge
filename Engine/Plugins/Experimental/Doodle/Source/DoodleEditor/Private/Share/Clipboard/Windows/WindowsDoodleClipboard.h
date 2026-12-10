// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Share/Clipboard/GenericPlatform/GenericDoodleClipboard.h"

namespace UE::Doodle
{

struct FWindowsDoodleClipboard : FGenericDoodleClipboard
{
	static bool SupportsImages();
	static bool CopyImage(FImageView InImage);
};

using FDoodleClipboard = FWindowsDoodleClipboard;

} // UE::Doodle
