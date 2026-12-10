// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "CaptureVisualsCommandlet.generated.h"

/**
 * Commandlet that runs the capture pipeline headlessly.
 *
 * Usage:
 *   UnrealEditor-Cmd <Project>.uproject -run=SemanticSearchCapture \
 *       -AssetList=<path/to/assets.txt> [-Timeout=<seconds>] [-WithCaption]
 *
 * assets.txt contains one object path per line, e.g.:
 *   /Game/Meshes/SM_Chair.SM_Chair
 *   /Game/Characters/SK_Soldier.SK_Soldier
 *
 * -WithCaption  also runs captioning, embedding, and JSON output (mirrors --WithCaption
 *               in SemanticSearch.CaptureVisuals.CaptureSelectedAssets --Headless --WithCaption).
 *
 * Without -WithCaption, captures (orbit/animation frames) are saved as PNGs only.
 *
 * Spawned automatically by SemanticSearch.CaptureVisuals.CaptureSelectedAssets --Headless.
 * Output: <Project>/Saved/SemanticSearchCapture/<timestamp>/Asset_N_<name>/{orbit}/
 */
UCLASS()
class USemanticSearchCaptureCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	USemanticSearchCaptureCommandlet();
	virtual int32 Main(const FString& Params) override;
};
