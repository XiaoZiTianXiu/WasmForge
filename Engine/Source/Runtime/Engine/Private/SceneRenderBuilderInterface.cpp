// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneRenderBuilderInterface.h"
#include "SceneRendererInterface.h"
#include "EngineModule.h"
#include "RendererInterface.h"

TUniquePtr<ISceneRenderBuilder> ISceneRenderBuilder::Create(FSceneInterface* SceneInterface)
{
	return GetRendererModule().CreateSceneRenderBuilder(SceneInterface);
}