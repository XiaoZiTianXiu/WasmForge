// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FPrimitiveSceneProxy;
class FSceneInterface;
class FCurveSkinningSceneExtensionProxy;

struct FCurveSkinningHandle
{
	int32  Index      = INDEX_NONE;
	uint32 Generation = 0;

	bool IsValid() const { return Index != INDEX_NONE; }
	void Reset()         { *this = FCurveSkinningHandle{}; }
};

/**
 * Public interface for registering scene proxies for Curve skinning
 */
class ICurveSkinningSceneExtension
{
public:
	virtual ~ICurveSkinningSceneExtension() = default;

	/**
	 * Register curve-skinning data for a primitive proxy.
	 * Must be called from the render thread.
	 */
	virtual FCurveSkinningHandle Register(FPrimitiveSceneProxy* OwningProxy, TUniquePtr<FCurveSkinningSceneExtensionProxy>&& InData) = 0;

	/**
	 * Release a previously-registered entry.
	 * Must be called from the render thread.
	 */
	virtual void Unregister(FCurveSkinningHandle Handle) = 0;

	/**
	 * Resolves the curve-skinning extension on the given scene, or returns
	 * nullptr if the extension is not present (e.g. unsupported platform).
	 */
	static RENDERER_API ICurveSkinningSceneExtension* Get(FSceneInterface& Scene);
};
