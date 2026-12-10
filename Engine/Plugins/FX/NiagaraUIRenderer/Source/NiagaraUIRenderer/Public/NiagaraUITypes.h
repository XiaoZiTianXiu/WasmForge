// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NiagaraCommon.h"
#include "NiagaraUITypes.generated.h"

class UMaterialInterface;
class UNiagaraUIRendererProperties;

/** Which world-space plane to project Niagara particle positions onto. */
UENUM(BlueprintType)
enum class ENiagaraUIScreenPlane : uint8
{
	/** Project X (right) and Y (up) — typical for effects simulated in the XY plane. */
	XY,
	/** Project X (right) and Z (up). */
	XZ,
	/** Project Y (right) and Z (up). */
	YZ,
};

struct FNiagaraUIRendererRenderData
{
	TWeakObjectPtr<const UNiagaraUIRendererProperties>	WeakProperties;
	TWeakObjectPtr<UMaterialInterface>					WeakMaterial;
	FNiagaraDataBufferRef								DataBuffer;
	int32												SortOrder = 0;
};

struct FNiagaraUIRenderData
{
	TArray<TUniquePtr<FNiagaraUIRendererRenderData>> RendererRenderDatas;
};

struct FNiagaraUIWidgetRenderData
{
	bool					bValid = false;
	FVector2f				LocalSize = FVector2f::ZeroVector;
	FVector2f				AbsoluteSize = FVector2f::ZeroVector;
	FVector2f				AbsolutePosition = FVector2f::ZeroVector;
	float					DPIScale = 1.0f;
	FVector2f				ScreenOrigin = FVector2f::ZeroVector;
	float					ScreenScale = 1.0f;
	ENiagaraUIScreenPlane	ScreenPlane = ENiagaraUIScreenPlane::XY;
};

