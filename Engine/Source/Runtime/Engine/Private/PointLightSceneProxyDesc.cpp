// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PointLightSceneProxyDesc.h"

void FPointLightSceneProxyDesc::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	Ar << LightFalloffExponent;
	Ar << SourceRadius;
	Ar << SoftSourceRadius;
	Ar << SourceLength;
	Ar << bUseInverseSquaredFalloff;
}