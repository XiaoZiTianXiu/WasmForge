// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIFwd.h"
#include "VT/RuntimeVirtualTextureEnum.h"

class URuntimeVirtualTexture;

namespace PCGVirtualTextureCommon
{
	enum class ENormalUnpackType : int32
	{
		None = 0,
		BC3BC3,
		BC5BC1,
		B5G6R5,
	};

	enum class EBaseColorUnpackType : int32
	{
		/** No unpacking is required. */
		None = 0,
		/** Base color is manually packed as SRGB. */
		SRGBUnpack,
		/** Base color is manually packed as YCoCg. */
		YCoCgUnpack,
	};

	struct FVirtualTextureLayer
	{
		void Initialize(const URuntimeVirtualTexture* VirtualTexture, uint32 LayerIndex, bool bSRGB);
		void Reset();
		bool IsValid() const;

		FShaderResourceViewRHIRef TextureSRV;
		FUintVector4 TextureUniforms = FUintVector4::ZeroValue;
	};

	struct FVirtualTexturePageTable
	{
		void Initialize(const URuntimeVirtualTexture* VirtualTexture);
		void Reset();
		bool IsValid() const;

		FTextureRHIRef PageTableRef;
		FTextureRHIRef PageTableIndirectionRef;
		bool bSinglePhysicalSpace = false;
		bool bIsAdaptive = false;
		FUintVector4 PageTableUniforms[2];
		FVector4 WorldToUVParameters[4];
	};
}
