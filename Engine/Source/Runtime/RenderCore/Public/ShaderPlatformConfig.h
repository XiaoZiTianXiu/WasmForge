// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/UnrealMemory.h"
#include "RHIShaderPlatform.h"

class FConfigCacheIni;

// Shader Platform Configuration
// 
// Similar to DataDrivenShaderPlatformInfo (DDSPI), but settings come from Engine config hierarchy. DDSPI is specifically for immutable shader platform
// capabilities, while SPC is for shader platform configuration.
// 
// Configs are stored in one section per shader platform with the same names that DDSPI uses.
// ex: [ShaderPlatform PCD3D_SM6] -> [ShaderPlatformConfig PCD3D_SM6]
//
// Interface initially built with static getters but those use per-platform structs with getters. While the static getters suffice for initial adoption, the
// ideal usage would be passing the per-platform struct around to code that needs them. This usage would make it easier to adopt "custom shader platforms" in
// the future.
//
// New fields need the following:
//   1. Value inside FPlatformConfig
//   2. Member getter inside FPlatformConfig
//   3. Static getter inside FShaderPlatformConfig
//   4. Default value inside FShaderPlatformConfig::FPlatformConfig::SetDefaultValues
//   5. Initialization inside FShaderPlatformConfig::FPlatformConfig::InitializeProperties
//   6. (optional) Engine defaults inside Base{Platform}Engine.ini
//   7. (optional) Preview override inside FShaderPlatformConfig::FPlatformConfig::InitializePropertiesForPreview
//

class FShaderPlatformConfig
{
public:
	struct FPlatformConfig
	{
		uint32 GetSubstrateMaxClosuresPerPixel() const
		{
			return SubstrateMaxClosuresPerPixel;
		}

		ERHIBindlessConfiguration GetBindlessConfiguration() const
		{
			return BindlessConfiguration;
		}

		/** Whether Nanite bindless shading is enabled for this platform. See UseNaniteBindlessShading(). */
		bool GetEnableNaniteBindlessShading() const
		{
			return bEnableNaniteBindlessShading;
		}

		/** Whether Nanite bindless rasterization is enabled for this platform. See UseNaniteBindlessRasterization(). */
		bool GetEnableNaniteBindlessRasterization() const
		{
			return bEnableNaniteBindlessRasterization;
		}

		/** Whether Nanite bindless pixel programmable materials are enabled for this platform. Requires bindless rasterization. See NaniteBindlessPixelProgrammableSupported(). */
		bool GetEnableNaniteBindlessPixelProgrammable() const
		{
			return bEnableNaniteBindlessPixelProgrammable;
		}

		/** Whether runtime virtual textures compile a compress shader that reads the BCn quality from a uniform (r.VT.RVT.DynamicCompressQuality), instead of using a fixed quality. */
		bool GetRuntimeVirtualTextureCompressDynamicQuality() const
		{
			return bRuntimeVirtualTextureCompressDynamicQuality;
		}

		/** Realtime BCn encoder quality (0-2) used by runtime virtual textures when not using dynamic quality. */
		uint32 GetRuntimeVirtualTextureCompressQuality() const
		{
			return RuntimeVirtualTextureCompressQuality;
		}

		/** Realtime BCn encoder quality (0-2) used by virtual texture adapters and texture collections. */
		uint32 GetVirtualTextureAdapterCompressQuality() const
		{
			return VirtualTextureAdapterCompressQuality;
		}

		bool IsValid() const
		{
			return bValidShaderPlatform;
		}

	protected:
		// Storing config section name for easy lookups
		FString ConfigSectionName;
		EShaderPlatform ShaderPlatform = SP_NumPlatforms;

		uint32 SubstrateMaxClosuresPerPixel{};
		ERHIBindlessConfiguration BindlessConfiguration{};
		bool bEnableNaniteBindlessShading = false;
		bool bEnableNaniteBindlessRasterization = false;
		bool bEnableNaniteBindlessPixelProgrammable = false;
		bool bRuntimeVirtualTextureCompressDynamicQuality = false;
		uint32 RuntimeVirtualTextureCompressQuality{};
		uint32 VirtualTextureAdapterCompressQuality{};

	protected:
		bool bValidShaderPlatform = false;
		bool bLoadedFromConfigFiles = false;

		FPlatformConfig();
		FPlatformConfig(const FPlatformConfig&) = default;

		void SetDefaultValues();

		void Initialize(EShaderPlatform ShaderPlatform);
		void InitializeProperties(const FConfigSection& InConfigSection);

#if WITH_EDITOR
		void InitializeForPreview(EShaderPlatform ShaderPlatform, const FPlatformConfig& RuntimeConfig);
		void InitializePropertiesForPreview(const FPlatformConfig& RuntimeConfig);
#endif

		friend class FShaderPlatformConfig;
	};

public:
	static FORCEINLINE_DEBUGGABLE const uint32 GetSubstrateMaxClosuresPerPixel(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetSubstrateMaxClosuresPerPixel();
	}

	static FORCEINLINE_DEBUGGABLE const ERHIBindlessConfiguration GetBindlessConfiguration(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetBindlessConfiguration();
	}

	/** Returns whether Nanite bindless-aware shading is enabled for the given platform. Requires BindlessConfiguration to be Minimal or higher. */
	static FORCEINLINE_DEBUGGABLE const bool GetEnableNaniteBindlessShading(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetEnableNaniteBindlessShading();
	}

	/** Returns whether Nanite bindless-aware rasterization is enabled for the given platform. Requires BindlessConfiguration to be Minimal or higher. */
	static FORCEINLINE_DEBUGGABLE const bool GetEnableNaniteBindlessRasterization(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetEnableNaniteBindlessRasterization();
	}

	/** Returns whether Nanite bindless-aware pixel programmable materials are enabled for the given platform. Requires BindlessConfiguration to be Minimal or higher. */
	static FORCEINLINE_DEBUGGABLE const bool GetEnableNaniteBindlessPixelProgrammable(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetEnableNaniteBindlessPixelProgrammable();
	}

	/** Whether runtime virtual textures compile a compress shader that reads the BCn quality from a uniform (r.VT.RVT.DynamicCompressQuality), instead of using a fixed quality. */
	static FORCEINLINE_DEBUGGABLE const bool GetRuntimeVirtualTextureCompressDynamicQuality(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetRuntimeVirtualTextureCompressDynamicQuality();
	}

	/** Realtime BCn encoder quality (0-2) used by runtime virtual textures when not using dynamic quality. */
	static FORCEINLINE_DEBUGGABLE const uint32 GetRuntimeVirtualTextureCompressQuality(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetRuntimeVirtualTextureCompressQuality();
	}

	/** Realtime BCn encoder quality (0-2) used by virtual texture adapters and texture collections. */
	static FORCEINLINE_DEBUGGABLE const uint32 GetVirtualTextureAdapterCompressQuality(const FStaticShaderPlatform Platform)
	{
		check(IsValid(Platform));
		return PlatformConfigs[Platform].GetVirtualTextureAdapterCompressQuality();
	}


	static FORCEINLINE_DEBUGGABLE const bool IsValid(const FStaticShaderPlatform Platform)
	{
		return PlatformConfigs[Platform].IsValid();
	}

	RENDERCORE_API static void Initialize();

private:
	RENDERCORE_API static FPlatformConfig PlatformConfigs[SP_NumPlatforms];
};
