// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureResult.h"
#include "CaptureSettings.h"
#include "Logging/LogMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSemanticSearchCapture, Log, All);

class UObject;
class UAnimationAsset;
class USkeletalMesh;

class FCaptureVisuals
{
public:
	FCaptureVisuals() = delete;

	static SEMANTICSEARCH_API void Orbit(
		const TArray<UObject*>& Objects,
		const FOrbitSettings&   OrbitSettings,
		bool                    bDisableShadows,
		FCaptureVisualsCallback OnComplete,
		FString                 DebugRootOverride = FString());

	static SEMANTICSEARCH_API void POV(
		const TArray<FTransform>& Transforms,
		int32 Width, int32 Height, float FOV,
		bool  bDisableShadows,
		FCaptureVisualsCallback OnComplete);

	// Delivers a one-element TArray<FCaptureResult> via OnComplete.
	static SEMANTICSEARCH_API void AssetThumbnail(
		UObject*         InAsset,
		int32            Resolution,
		FCaptureVisualsCallback OnComplete);

	static SEMANTICSEARCH_API void Animation(
		USkeletalMesh*          Mesh,
		UAnimationAsset*        Anim,
		int32                   Resolution,
		FCaptureVisualsCallback OnComplete);

};
