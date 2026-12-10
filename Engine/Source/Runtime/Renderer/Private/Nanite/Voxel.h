// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FRDGBuilder;
class FScene;
class FViewInfo;
struct FMinimalSceneTextures;

namespace Nanite
{

void DrawVisibleBricks(
	FRDGBuilder& GraphBuilder,
	FScene& Scene,
	const FViewInfo& View,
	FMinimalSceneTextures& SceneTextures );

}