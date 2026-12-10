// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RectLightSceneProxyDesc.h"

void FRectLightSceneProxyDesc::Serialize(FArchive& Ar)
{
	FLocalLightSceneProxyDesc::Serialize(Ar);

	Ar << SourceWidth;
	Ar << SourceHeight;
	Ar << BarnDoorAngle;
	Ar << BarnDoorLength;
	Ar << LightFunctionConeAngle;
	Ar << SourceTexture;
	Ar << SourceTextureScale;
	Ar << SourceTextureOffset;
}
