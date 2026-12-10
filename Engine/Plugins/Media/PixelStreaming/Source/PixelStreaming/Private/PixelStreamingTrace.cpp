// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelStreamingTrace.h"

#include "Trace/Trace.inl"

UE_TRACE_CHANNEL_DEFINE(PixelStreamingChannel, "Traces PixelStreaming (first generation) remote rendering and streaming operations including video \
encoding / decoding (hardware / software / VPX), audio processing, streaming state, and performance metrics for debugging \
streaming sessions.");
