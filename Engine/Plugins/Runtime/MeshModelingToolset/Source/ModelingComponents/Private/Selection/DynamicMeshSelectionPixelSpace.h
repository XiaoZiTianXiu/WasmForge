// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/IntRect.h"
#include "Math/Vector2D.h"

namespace UE::Geometry
{

struct FDynamicMeshSelectionPixelSpace
{
	FIntRect ViewRect;
	FIntRect UnscaledViewRect;

	bool IsValid() const
	{
		return ViewRect.Area() > 0 && UnscaledViewRect.Area() > 0;
	}

	float UnscaledToViewPixels(float InUnscaledPixels) const
	{
		return InUnscaledPixels * (float)ViewRect.Width() / (float)UnscaledViewRect.Width();
	}

	FVector2D ViewportToViewPixelPosition(const FVector2D& InViewportPosition) const
	{
		const FVector2D PixelScale = FVector2D(ViewRect.Size()) / FVector2D(UnscaledViewRect.Size());
		return (InViewportPosition - FVector2D(UnscaledViewRect.Min)) * PixelScale;
	}
};

} // namespace UE::Geometry
