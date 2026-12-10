// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SystemTextures.h"

inline FRDGTextureRef OrWhite2DIfNull(FRDGBuilder& GraphBuilder, FRDGTextureRef Texture)
{
	return Texture ? Texture : GSystemTextures.GetWhiteDummy(GraphBuilder);
}

inline FRDGTextureRef OrBlack2DIfNull(FRDGBuilder& GraphBuilder, FRDGTextureRef Texture)
{
	return Texture ? Texture : GSystemTextures.GetBlackDummy(GraphBuilder);
}

inline FRDGTextureRef OrBlack2DArrayIfNull(FRDGBuilder& GraphBuilder, FRDGTextureRef Texture)
{
	return Texture ? Texture : GSystemTextures.GetBlackArrayDummy(GraphBuilder);
}

inline FRDGTextureRef OrBlack3DIfNull(FRDGBuilder& GraphBuilder, FRDGTextureRef Texture)
{
	return Texture ? Texture : GSystemTextures.GetVolumetricBlackDummy(GraphBuilder);
}

inline FRDGTextureRef OrBlack3DUintIfNull(FRDGBuilder& GraphBuilder, FRDGTextureRef Texture)
{
	return Texture ? Texture : GSystemTextures.GetVolumetricBlackUintDummy(GraphBuilder);
}

inline void SetBlack2DIfNull(FRDGBuilder& GraphBuilder, FRDGTextureRef& Texture)
{
	if (!Texture)
	{
		Texture = GSystemTextures.GetBlackDummy(GraphBuilder);
	}
}

inline void SetBlack3DIfNull(FRDGBuilder& GraphBuilder, FRDGTextureRef& Texture)
{
	if (!Texture)
	{
		Texture = GSystemTextures.GetVolumetricBlackDummy(GraphBuilder);
	}
}
