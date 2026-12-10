// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::CaptureManager
{
// Replaces any invalid package path characters 
CAPTUREUTILS_API void SanitizePackagePath(FString& OutPath, FString::ElementType InReplaceWith = TEXT('_'));

// Replaces any invalid object name characters 
CAPTUREUTILS_API void SanitizeAssetName(FString& OutPath, FString::ElementType InReplaceWith = TEXT('_'));

}
