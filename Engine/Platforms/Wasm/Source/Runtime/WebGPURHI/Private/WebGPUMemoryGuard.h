// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge WebGPU VRAM & Wasm Linear Heap Watermark Guard.

#pragma once

#include "CoreMinimal.h"

namespace UE::WebGPU
{
	enum class EMemoryGuardState : uint8
	{
		Normal = 0,
		Pressure = 1,
		Critical = 2,
	};

	struct FMemoryGuardSnapshot
	{
		bool bEnabled = false;
		EMemoryGuardState State = EMemoryGuardState::Normal;
		uint64 TextureBytes = 0;
		uint64 BufferBytes = 0;
		uint64 VramBudgetBytes = 0;
		uint64 HeapUsedBytes = 0;
		uint64 HeapBudgetBytes = 0;
		float VramRatio = 0.0f;
		float HeapRatio = 0.0f;
		int32 ActivePoolSizeMB = 0;
		float ActiveScreenPercentage = 100.0f;
		uint32 TrimCount = 0;
	};

	/** Lock-free live GPU resource byte counters updated by FWebGPUTexture and FWebGPUBuffer. */
	void MemoryGuardAddTextureBytes(uint64 Bytes);
	void MemoryGuardRemoveTextureBytes(uint64 Bytes);
	void MemoryGuardAddBufferBytes(uint64 Bytes);
	void MemoryGuardRemoveBufferBytes(uint64 Bytes);

	/** Executor thread: evaluates VRAM & heap pressure once per second and applies 3-tier hysteresis controls. */
	void TickMemoryGuard(uint64 Frame);

	/** Any thread: reads the most recent guard telemetry snapshot. */
	FMemoryGuardSnapshot GetMemoryGuardSnapshot();
}
