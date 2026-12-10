// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraUISlateRenderContext.h"

#include "Rendering/DrawElementTypes.h"

FNiagaraUISlateRenderContext::FNiagaraUISlateRenderContext(FMaterialCacheMap& InCacheMap, const FGeometry& InAllottedGeometry, FSlateWindowElementList& InOutDrawElements)
	: FNiagaraUIRenderContext(InCacheMap, InAllottedGeometry)
	, OutDrawElements(InOutDrawElements)
{
}

void FNiagaraUISlateRenderContext::DrawCustomVerts(const UMaterialInterface* Material, const TArray<FSlateVertex>& Vertices, const TArray<SlateIndex>& Indices) const
{
	if (!Material)
	{
		//-TODO: Use default material??
		return;
	}

	const FSlateResourceHandle& Handle = GetOrCreateMaterialHandle(Material);
	if (!Handle.IsValid())
	{
		return;
	}

	FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, Handle, Vertices, Indices, nullptr, 0, 0, DrawEffect);
}

