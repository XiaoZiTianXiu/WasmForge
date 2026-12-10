// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"

class FSceneInterface;
class FDeferredDecalProxy;
class FPrimitiveSceneProxy;

class FFastGeoDestroyRenderStateContext
{
public:
	FFastGeoDestroyRenderStateContext(FSceneInterface* InScene);
	~FFastGeoDestroyRenderStateContext();

	static void DestroyProxy(FFastGeoDestroyRenderStateContext* InContext, FPrimitiveSceneProxy* InPrimitiveSceneProxy, FSceneInterface* InScene);
	static void DestroyProxy(FFastGeoDestroyRenderStateContext* InContext, FDeferredDecalProxy* InDeferredDecalProxy, FSceneInterface* InScene);

private:
	FSceneInterface* Scene;
	TArray<FPrimitiveSceneProxy*> PrimitiveSceneProxies;
	TArray<FDeferredDecalProxy*> DeferredDecalProxies;
};