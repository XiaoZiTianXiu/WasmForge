// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "RenderResource.h"
#include "Containers/ResourceArray.h"
#include "ProfilingDebugging/CookStats.h"
#include "SubUVDerivedData.generated.h"

class UTexture2D;

#if ENABLE_COOK_STATS
class SubUVAnimationCookStats
{
public:
	static ENGINE_API FCookStats::FDDCResourceUsageStats UsageStats;
	static ENGINE_API FCookStatsManager::FAutoRegisterCallback RegisterCookStats;
};
#endif

// Can change this guid to force SubUV derived data to be regenerated on next load
#define SUBUV_DERIVEDDATA_VER TEXT("9E83F251AF83E44D8192C237A7C2433E")

/**
 * More bounding vertices results in reduced overdraw, but adds more triangle overhead.
 * The eight vertex mode is best used when the SubUV texture has a lot of space to cut out that is not captured by the four vertex version,
 * and when the particles using the texture will be few and large.
 */
UENUM()
enum ESubUVBoundingVertexCount : int
{
	BVC_FourVertices,
	BVC_EightVertices
};

UENUM()
enum EOpacitySourceMode : int
{
	OSM_Alpha,
	OSM_ColorBrightness,
	OSM_RedChannel,
	OSM_GreenChannel,
	OSM_BlueChannel
};

class FSubUVDerivedData
{
public:
	TArray<FVector2f> BoundingGeometry;

	static ENGINE_API FString GetDDCKeyString(const FGuid& StateId, int32 SizeX, int32 SizeY, int32 Mode, float AlphaThreshold, int32 OpacitySourceMode);
	static ENGINE_API void GetFeedback(UTexture2D* SubUVTexture, int32 SubImages_Horizontal, int32 SubImages_Vertical, ESubUVBoundingVertexCount BoundingMode, float AlphaThreshold, EOpacitySourceMode OpacitySourceMode,
		TArray<FText>& OutErrors, TArray<FText>& OutWarnings, TArray<FText>& OutInfo);
	ENGINE_API void Serialize(FStructuredArchive::FSlot Slot);
	ENGINE_API void Build(UTexture2D* SubUVTexture, int32 SubImages_Horizontal, int32 SubImages_Vertical, ESubUVBoundingVertexCount BoundingMode, float AlphaThreshold, EOpacitySourceMode OpacitySourceMode);
};

class FSubUVBoundingGeometryBuffer : public FVertexBuffer
{
public:
	TArray<FVector2f>* Vertices;
	FShaderResourceViewRHIRef ShaderResourceView;

	ENGINE_API FSubUVBoundingGeometryBuffer();
	ENGINE_API FSubUVBoundingGeometryBuffer(TArray<FVector2f>* InVertices);
	ENGINE_API ~FSubUVBoundingGeometryBuffer();

	ENGINE_API virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	ENGINE_API virtual void ReleaseRHI() override;
};

using FSubUVVertexResourceArray UE_DEPRECATED(5.5, "FResourceArrayUploadArrayView should be used directly.") = FResourceArrayUploadArrayView;
