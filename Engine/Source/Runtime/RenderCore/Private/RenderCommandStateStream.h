// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Build.h"

#if WITH_STATE_STREAM

#include "Templates/Function.h"

class FRHICommandListImmediate;
class FRenderCommandTag;

////////////////////////////////////////////////////////////////////////////////////////////////////

inline constexpr uint32 RenderCommandStateStreamId = 14;

// This will take Function if returning true
bool RenderCommandStateStream_AddCommand(TUniqueFunction<void(FRHICommandListImmediate&)>& Function, const FRenderCommandTag& Tag);

////////////////////////////////////////////////////////////////////////////////////////////////////

#endif