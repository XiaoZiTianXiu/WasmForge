// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Static properties of Wasm. Shared with the Win64 editor's Wasm target platform, so
// this header includes nothing from Emscripten.

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformProperties.h"

template<bool HAS_EDITOR_DATA>
struct FWasmPlatformProperties : public FGenericPlatformProperties
{
	static constexpr UE_FORCEINLINE_HINT bool HasEditorOnlyData() { return HAS_EDITOR_DATA; }
	static constexpr UE_FORCEINLINE_HINT const char* PlatformName() { return "Wasm"; }
	static constexpr UE_FORCEINLINE_HINT const char* IniPlatformName() { return "Wasm"; }
	static constexpr UE_FORCEINLINE_HINT const TCHAR* GetRuntimeSettingsClassName() { return TEXT("/Script/WasmTargetPlatform.WasmTargetSettings"); }
	static constexpr UE_FORCEINLINE_HINT bool IsGameOnly() { return true; }
	static constexpr UE_FORCEINLINE_HINT bool RequiresCookedData() { return true; }
	static constexpr UE_FORCEINLINE_HINT bool RequiresUserCredentials() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsMultipleGameInstances() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsWindowedMode() { return true; }
	static constexpr UE_FORCEINLINE_HINT bool AllowsFramerateSmoothing() { return true; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsAudioStreaming() { return true; }
	// True as on Android (Vulkan SM5). AllowHighQualityLightmaps() still gives the mobile tier (ES3_1) low-quality
	// lightmaps; the desktop tier (SP_WEBGPU_SM5, not a mobile platform) needs high-quality ones, or FLightMap's console check
	// (LightMap.cpp) stops it at boot. The cooker keeps them only for a desktop-tier project (WasmTargetPlatformSettings.h).
	static constexpr UE_FORCEINLINE_HINT bool SupportsHighQualityLightmaps() { return true; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsLowQualityLightmaps() { return true; }
	// True as on Android. This is the stationary lights' distance-field shadow maps (FShadowMap2D::Serialize): with
	// false the cook wrote no shadow-map textures, so stationary lights lost their static shadowing on both tiers
	static constexpr UE_FORCEINLINE_HINT bool SupportsDistanceFieldShadows() { return true; }
	// Mesh distance fields: the Wasm target platform keeps them only in a desktop-tier cook (WasmTargetPlatformSettings.h)
	static constexpr UE_FORCEINLINE_HINT bool SupportsDistanceFieldAO() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsTextureStreaming() { return true; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsMemoryMappedFiles() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsRayTracing() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsLumenGI() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool HasFixedResolution() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsMinimize() { return false; }
	static constexpr UE_FORCEINLINE_HINT bool SupportsQuit() { return true; }
	static constexpr UE_FORCEINLINE_HINT bool AllowsCallStackDumpDuringAssert() { return true; }
	static constexpr UE_FORCEINLINE_HINT int64 GetMemoryMappingAlignment() { return 65536; }
	static constexpr UE_FORCEINLINE_HINT float GetVariantPriority() { return 1.0f; }
};

#ifdef PROPERTY_HEADER_SHOULD_DEFINE_TYPE
typedef FWasmPlatformProperties<WITH_EDITORONLY_DATA> FPlatformProperties;
#endif
