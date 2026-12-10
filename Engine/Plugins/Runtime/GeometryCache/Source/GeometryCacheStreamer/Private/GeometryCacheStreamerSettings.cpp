// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCacheStreamerSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GeometryCacheStreamerSettings)

	 
UGeometryCacheStreamerSettings::UGeometryCacheStreamerSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("Geometry Cache");

	LookAheadBuffer = 4.0f;
	MaxMemoryAllowed = 4096.0f;
}

