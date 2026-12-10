// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VisualLogger/VisualLoggerDefines.h"

#if UE_DEBUG_RENDERING_ENABLED

#include "Containers/StringView.h"
#include "DebugDraw.h"
#include "Math/Color.h"
#include "Math/Vector.h"

#define UE_API DEBUGDRAW_API

namespace UE::DebugDraw
{
	/**
	 * Enqueue a world-anchored label into the DebugDraw label pool.
	 *
	 * Producer side of the lock-free pool that mirrors FLinePool / FTrianglePool.
	 * Reserves a slot and memcpys the description inline (256-char inline buffer) so the sink hot path is allocation-free.
	 * Safe to call from any thread.
	 *
	 * Description is captured by value; its backing storage may go out of scope on return.
	 * Strings longer than the inline buffer are truncated.
	 *
	 * FrustumCullPolicy controls whether the pool's IsInFrustum check (and UE::DebugDraw::Text's GT-side cull) runs for this entry.
	 * Producers that have already culled against a known-correct view (e.g. an editor canvas's FSceneView) should pass Skip
	 * to bypass both checks and sidestep the CaptureFrameContext multi-view-family publish race.
	 *
	 * End-of-frame cull pipeline (cheapest first): distance sanity guard (UE.DebugDraw.Text.MaxDistance), frustum cull, top-N keep-nearest (UE.DebugDraw.Label.MaxPerFrame).
	 * Survivors render via UE::DebugDraw::Text at EDepthTest::AlwaysOnTop in submission-order reverse (nearest wins overlap).
	 */
	UE_API void EnqueueLabel(const FVector& WorldLocation,
		const FColor& Color,
		FStringView Description,
		EFrustumCullPolicy FrustumCullPolicy = EFrustumCullPolicy::Apply);
}

#undef UE_API

#endif // UE_DEBUG_RENDERING_ENABLED
