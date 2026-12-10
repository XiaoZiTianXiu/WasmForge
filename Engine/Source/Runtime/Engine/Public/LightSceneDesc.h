// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LightSceneProxy.h"

struct FLightSceneDesc
{
	const FTransform& GetTransform() const
	{
		return Transform;
	}

	FVector4 GetPosition() const
	{
		return FVector4(GetTransform().GetLocation(), 1);
	}

	FLightSceneProxy* GetSceneProxy() const
	{
		return SceneProxy;
	}

	FTransform Transform = FTransform::Identity;
	FLightSceneProxy* SceneProxy = nullptr;
};