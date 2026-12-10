// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NiagaraUIRenderContext.h"

class FNiagaraUISlateRenderContext : public FNiagaraUIRenderContext
{
public:
	explicit FNiagaraUISlateRenderContext(FMaterialCacheMap& InCacheMap, const FGeometry& InAllottedGeometry, FSlateWindowElementList& InOutDrawElements);
	virtual ~FNiagaraUISlateRenderContext() = default;

	virtual void DrawCustomVerts(const UMaterialInterface* Material, const TArray<FSlateVertex>& Vertices, const TArray<SlateIndex>& Indices) const override;

private:
	FSlateWindowElementList& OutDrawElements;
};
