// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSlateSceneDrawParams.h"

namespace UE::Doodle
{

bool FSlateSceneDrawParams::Equals(const FSlateSceneDrawParams& InOther) const
{
	constexpr float Tolerance = UE_KINDA_SMALL_NUMBER;

	return CanvasRect == InOther.CanvasRect
		&& ClippingRect == InOther.ClippingRect
		&& Viewport.Equals(InOther.Viewport, Tolerance)
		&& FMath::IsNearlyEqual(DPIScale, InOther.DPIScale, Tolerance)
		&& FMath::IsNearlyEqual(GeometryScale, InOther.GeometryScale, Tolerance)
		&& FMath::IsNearlyEqual(GlobalOpacity, InOther.GlobalOpacity, Tolerance)
		&& GeometryOffset.Equals(InOther.GeometryOffset, Tolerance)
		&& SelectionOutlineColor.Equals(InOther.SelectionOutlineColor, Tolerance)
		&& SelectionOutlineThickness == InOther.SelectionOutlineThickness
		&& bDrawSelectionOutline == InOther.bDrawSelectionOutline
		&& bCacheScene == InOther.bCacheScene
		&& SizeMode == InOther.SizeMode;
}

} // UE::Doodle
