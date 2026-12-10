// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

/**
 * Canonical names for UE.DebugDraw.* console variables.
 *
 * Single namespace prefix for the entire DebugDraw module so external references (Editor Preferences mirroring, scripts, layout configs) all match.
 */
namespace UE::DebugDraw::CVarNames
{
	// Capacity / primary-toggle
	inline constexpr const TCHAR* MaxLines = TEXT("UE.DebugDraw.MaxLines");
	inline constexpr const TCHAR* MaxTriangles = TEXT("UE.DebugDraw.MaxTriangles");
	inline constexpr const TCHAR* Enabled = TEXT("UE.DebugDraw.Enabled");
	inline constexpr const TCHAR* AutoShrink = TEXT("UE.DebugDraw.AutoShrink");

	// Render-state knobs
	inline constexpr const TCHAR* SortTranslucent = TEXT("UE.DebugDraw.SortTranslucent");

	// Per-shape quality knobs.
	inline constexpr const TCHAR* SegmentMultiplier = TEXT("UE.DebugDraw.SegmentMultiplier");
	inline constexpr const TCHAR* SphereMaxSides = TEXT("UE.DebugDraw.SphereMaxSides");
	inline constexpr const TCHAR* TransparencyEnabled = TEXT("UE.DebugDraw.TransparencyEnabled");
	inline constexpr const TCHAR* WorldDepthEnabled = TEXT("UE.DebugDraw.WorldDepthEnabled");
	inline constexpr const TCHAR* SolidOutline = TEXT("UE.DebugDraw.SolidOutline");
	inline constexpr const TCHAR* FakeLightingAmplitude = TEXT("UE.DebugDraw.FakeLightingAmplitude");

	// Shader text pipeline
	inline constexpr const TCHAR* TextMaxGlyphs = TEXT("UE.DebugDraw.Text.MaxGlyphs");
	inline constexpr const TCHAR* TextEnabled = TEXT("UE.DebugDraw.Text.Enabled");
	inline constexpr const TCHAR* TextMaxDistance = TEXT("UE.DebugDraw.Text.MaxDistance");
	inline constexpr const TCHAR* TextFontSize = TEXT("UE.DebugDraw.Text.FontSize");
	inline constexpr const TCHAR* TextWdTrSortThreshold = TEXT("UE.DebugDraw.Text.WdTrSortThreshold");
	inline constexpr const TCHAR* TextLogStats = TEXT("UE.DebugDraw.Text.LogStats");

	// Label pool
	inline constexpr const TCHAR* LabelEnabled = TEXT("UE.DebugDraw.Label.Enabled");
	inline constexpr const TCHAR* LabelMaxSlots = TEXT("UE.DebugDraw.Label.MaxSlots");
	inline constexpr const TCHAR* LabelMaxPerFrame = TEXT("UE.DebugDraw.Label.MaxPerFrame");
	inline constexpr const TCHAR* LabelLogStats = TEXT("UE.DebugDraw.Label.LogStats");
}
