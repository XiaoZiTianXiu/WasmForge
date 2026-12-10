// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneView.h"

class FMegaLightsViewFamilyConfig : public ISceneViewFamilyExtentionData
{
public:
	// Exported so every module shares one identifier instance (the extension-data lookup compares pointers).
	static RENDERER_API const TCHAR* const GSubclassIdentifier;
	virtual const TCHAR* GetSubclassIdentifier() const override
	{
		return GSubclassIdentifier;
	}

	// <0 leaves the corresponding r.MegaLights CVar in effect.

	// GBuffer input only; hair strands and front-layer translucency keep their CVar sample count.
	int32 NumSamplesPerPixelOverride = -1;
	// 0 disables guide-by-history, values above 0 enable it.
	int32 GuideByHistoryOverride = -1;
	// Values above 1 enable reference-mode accumulation (editor-only shaders; ignored in cooked builds).
	int32 ReferenceNumShadingPassOverride = -1;
};
