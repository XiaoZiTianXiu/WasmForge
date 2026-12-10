// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FRHICommandListImmediate;
class FRHITexture;


namespace DisplayClusterMediaHelpers
{
	namespace MediaId
	{
		/** Helper for media ID generation */
		enum class EMediaDeviceType : uint8
		{
			Input,
			Output
		};

		/** Helper for media ID generation */
		enum class EMediaOwnerType : uint8
		{
			Backbuffer,
			Viewport,
			ICVFXCamera,
			BloomMap
		};

		/** Generate media ID for a specific entity */
		FString GenerateMediaId(EMediaDeviceType DeviceType, EMediaOwnerType OwnerType, const FString& NodeId, const FString& DCRAName, const FString& OwnerName, uint8 Index, const FIntPoint* InTilePos = nullptr);
	}

	/** Generates internal ICVFX viewport IDs */
	FString GenerateICVFXViewportName(const FString& ClusterNodeId, const FString& ICVFXCameraName);

	/** Generates viewport tile IDs */
	FString GenerateTileViewportName(const FString& InViewportId, const FIntPoint& InTilePos);

	/** Generates viewport tile IDs for an ICVFX camera */
	FString GenerateICVFXTileViewportName(const FString& ClusterNodeId, const FString& ICVFXCameraName, const FIntPoint& InTilePos);

	/** Copy and resize an RHI texture */
	void ResampleTexture_RenderThread(FRHICommandListImmediate& RHICmdList, FRHITexture* SrcTexture, FRHITexture* DstTexture, const FIntRect& SrcRect, const FIntRect& DstRect);
}
