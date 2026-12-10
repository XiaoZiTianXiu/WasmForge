// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// HEADER_UNIT_SKIP - Must be included through D3D12Submission.h

#ifndef PLATFORM_COMPILER_IWYU
#include "D3D12Submission.h" // Circular include
#endif

#include "D3D12Tracing.h"

// Standard Windows implementation, used to mark the type as 'final'.
struct FD3D12Payload final : public FD3D12PayloadBase
{
	FD3D12Payload(FD3D12Queue& Queue)
		: FD3D12PayloadBase(Queue)
	{
		IF_RENDER_TRACING_ENABLED(RenderTracing::D3D12::PayloadCreated(this, Queue));
	}
};
