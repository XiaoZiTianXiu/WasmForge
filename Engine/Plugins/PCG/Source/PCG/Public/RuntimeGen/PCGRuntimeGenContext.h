// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class APCGWorldActor;
class UWorld;

/** Runtime generation scheduler context information. */
struct FPCGRuntimeGenContext
{
	UWorld* World = nullptr;
	const APCGWorldActor* PCGWorldActor = nullptr;

	bool bAnyRuntimeGenSourcesExist = false;
	bool bAnySourcesUseFrustumCulling = false;
	bool bAnySourcesUse2DGrids = false;
	bool bAnySourcesUse3DGrids = false;
};
