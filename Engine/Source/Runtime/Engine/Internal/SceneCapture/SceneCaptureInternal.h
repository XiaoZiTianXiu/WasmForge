// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FSceneInterface;
class FSceneViewFamily;
class ISceneRenderBuilder;

/**
 * Internal function called from FRendererModule::BeginRenderingViewFamilies.  List of view families is required to handle captures where
 * USceneCaptureComponent2D::ShouldRenderWithMainViewFamily() is true.
 */
ENGINE_API void SceneCaptureUpdateDeferredCapturesInternal(FSceneInterface* Scene, TConstArrayView<const FSceneViewFamily*> ViewFamilies, ISceneRenderBuilder& SceneRenderBuilder);
