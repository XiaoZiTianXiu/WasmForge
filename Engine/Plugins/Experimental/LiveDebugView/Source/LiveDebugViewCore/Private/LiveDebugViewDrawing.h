// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "LiveDebugViewResult.h"

class UCanvas;
class UWorld;

namespace UE::LiveDebugView
{

/** Draws a result's world shapes for this frame. Text shapes are drawn by DrawResultsOnCanvas. */
void DrawShapes(const UWorld& World, const FViewResult& Result);

/** Draws the results' text labels and tables on a debug canvas, stacking tables per screen anchor. Skips nulls. */
void DrawResultsOnCanvas(UCanvas& Canvas, TConstArrayView<const FViewResult*> Results);

} // namespace UE::LiveDebugView
