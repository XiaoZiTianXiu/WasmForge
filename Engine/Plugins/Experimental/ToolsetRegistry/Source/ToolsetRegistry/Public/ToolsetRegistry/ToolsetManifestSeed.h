// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "ToolsetManifestSeed.generated.h"

/**
 * Seed asset for cook-time toolset manifest generation.
 *
 * ToolsetRegistry ships the only instance, at /ToolsetRegistry/ToolsetManifestSeed. The seed itself
 * is empty -- it exists only so the cooker can attach FToolsetManifestCookPackageSplitter to it.
 * During cook, the splitter emits one UToolsetRegistryManifest per module that registered a toolset
 * with AIRuntimeCallable tools, at /ToolsetRegistry/ToolsetManifestSeed/_Generated_/<ModuleName>.
 */
UCLASS(MinimalAPI)
class UToolsetManifestSeed : public UObject
{
	GENERATED_BODY()
};
