// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PointLightSceneProxyDesc.h"

struct FSpotLightSceneProxyDesc : public FPointLightSceneProxyDesc
{
	typedef FPointLightSceneProxyDesc Super;

	FSpotLightSceneProxyDesc() = default;
	virtual ~FSpotLightSceneProxyDesc() = default;
	ENGINE_API virtual void Serialize(FArchive& Ar) override;

	/** Inner cone angle (degree) */
	float InnerConeAngle = 0.0f;

	/** Outer cone angle (degree) */
	float OuterConeAngle = 0.0f;
};