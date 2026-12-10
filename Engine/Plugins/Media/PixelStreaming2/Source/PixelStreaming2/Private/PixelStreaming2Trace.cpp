// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreaming2Trace.h"

#include "Trace/Trace.inl"

UE_TRACE_CHANNEL_DEFINE(PixelStreaming2Channel, "Traces PixelStreaming2 operations including video/audio streaming, video source/sink management, thread \
operations, capture pipeline, and streaming performance metrics for debugging client streaming sessions.");
