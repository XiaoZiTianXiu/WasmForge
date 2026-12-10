// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9 compat: force-included into SceneCaptureToolset by its Build.cs (5.9-only file; ports/tools.md).
// Maps UE6 names this toolset uses onto 5.8's. Every macro name below is absent from 5.8's headers, so defining it
// before any engine header changes nothing else.

#pragma once

#if UE59_COMPAT

// EDisplayOutputFormat: UE6 renamed the 1000-nit values and marked the 2000-nit ones deprecated (59427951); same values.
#define HDR_ST2084 HDR_ACES_1000nit_ST2084
#define HDR_scRGB HDR_ACES_1000nit_ScRGB
#define HDR_ACES_2000nit_ST2084_DEPRECATED HDR_ACES_2000nit_ST2084
#define HDR_ACES_2000nit_ScRGB_DEPRECATED HDR_ACES_2000nit_ScRGB

// Tests: UE6 editor API names with a 5.8 equivalent.
#define HasValidLockedElement HasValidLockedActor    // FLevelViewportActorLock (UE6 locks TEDS elements)

#endif
