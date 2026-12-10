// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AxFImporterOptions.h"

UAxFImporterOptions::UAxFImporterOptions(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
	MetersPerSceneUnit = 0.16f;
}

