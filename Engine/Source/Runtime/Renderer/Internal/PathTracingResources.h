// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FRDGTexture;

struct FPathTracingResources
{
	FRDGTexture* DenoisedRadiance = nullptr;
	FRDGTexture* Radiance = nullptr;
	FRDGTexture* Albedo = nullptr;
	FRDGTexture* Normal = nullptr;
	FRDGTexture* Variance = nullptr;
	
	bool bPostProcessEnabled = false;
};

struct FPathTracingRealtimeDenoiserResources
{
	FRDGTexture* DiffuseColor = nullptr;
	FRDGTexture* SpecularColor = nullptr;
	FRDGTexture* Roughness = nullptr;
	FRDGTexture* Normal = nullptr;
	FRDGTexture* LinearDepth = nullptr;
};
