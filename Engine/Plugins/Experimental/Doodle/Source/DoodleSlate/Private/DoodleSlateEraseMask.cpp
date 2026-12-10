// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSlateEraseMask.h"
#include "Containers/ArrayView.h"
#include "DoodleSlateCanvasDrawerFunctions.h"
#include "RenderGraphBuilder.h"

namespace UE::Doodle
{

void FSlateEraseMask::SetPlacement_RenderThread(const FSlateEraseMaskPlacement& InPlacement)
{
	Placement = InPlacement;
}

void FSlateEraseMask::UpdatePath_RenderThread(int32 InFirstChangedPoint, TConstArrayView<FSlateEraseMaskPoint> InPoints, const FEraserStyle& InStyle)
{
	Points.SetNum(FMath::Clamp(InFirstChangedPoint, 0, Points.Num()));
	Points.Append(InPoints);
	Style = InStyle;
}

void FSlateEraseMask::Clear_RenderThread()
{
	Points.Empty();
}

bool FSlateEraseMask::IsSoft_RenderThread() const
{
	return !Points.IsEmpty() && !Style.Tip.IsHard();
}

FRDGTexture* FSlateEraseMask::GetTexture_RenderThread(FRDGBuilder& InGraphBuilder, FIntPoint InExtent)
{
	if (Points.IsEmpty())
	{
		return nullptr;
	}

	// The clear color hides nothing. Red 1 is far outside the fully hidden area, and green 1 is fully visible.
	const FRDGTextureDesc TextureDesc = FRDGTextureDesc::Create2D(InExtent
		, PF_R8G8
		, FClearValueBinding(FLinearColor(1.f, 1.f, 0.f, 0.f))
		, TexCreate_RenderTargetable | TexCreate_ShaderResource);

	FRDGTexture* const MaskTexture = InGraphBuilder.CreateTexture(TextureDesc, TEXT("DoodleEraseMask"));

	AddEraseMaskPass_RenderThread(InGraphBuilder, MaskTexture, Points, Placement, Style);

	return MaskTexture;
}

} // UE::Doodle
