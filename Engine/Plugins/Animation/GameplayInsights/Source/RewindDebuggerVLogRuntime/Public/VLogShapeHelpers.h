// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VisualLogger/VisualLoggerDefines.h"

#if UE_DEBUG_RENDERING_ENABLED

#include "Containers/ArrayView.h"
#include "DebugDraw.h"
#include "Math/Color.h"
#include "Math/Vector.h"

#define UE_API REWINDDEBUGGERVLOGRUNTIME_API

namespace UE::RewindDebugger::VLog
{
	/**
	 * Emit a NavAreaMesh-style prism (UE_VLOG_PULLEDCONVEX): walls between MinZ and MaxZ, top + bottom caps, and top + bottom edge outlines.
	 * Both the live immediate-render sink (FImmediateRenderSink) and the trace replay path (FVisualLogEntryRenderer) need this exact decomposition;
	 * centralizing it here is the only way to keep them in lockstep when the geometry recipe changes.
	 *
	 * @param Points  Convex polygon footprint in world space. Z is ignored (replaced by MinZ/MaxZ). Caller passes the unique vertex set, no sentinel/duplicate.
	 * @param MinZ    Bottom-cap Z, in world space.
	 * @param MaxZ    Top-cap Z, in world space.
	 * @param Color   Fill + outline color. Walls and caps emit double-winding so the prism is visible from inside-the-shape camera positions and from below.
	 * @param Depth   Depth behavior for the prism
	 */
	UE_API void DrawNavAreaPrism(TArrayView<const FVector> Points, double MinZ, double MaxZ, const FColor& Color, DebugDraw::EDepthTest Depth = DebugDraw::EDepthTest::WorldDepth);
}

#undef UE_API

#endif // UE_DEBUG_RENDERING_ENABLED
