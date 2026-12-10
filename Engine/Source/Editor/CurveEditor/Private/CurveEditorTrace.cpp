// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveEditorTrace.h"

#include "Trace/Detail/Channel.h"

UE_TRACE_CHANNEL_DEFINE(CurveEditorChannel, "Curve Editor-specific CPU profiling events. Tracks performance of curve editing operations including key modifications, curve snapshots, diff calculations, and selection operations.");
