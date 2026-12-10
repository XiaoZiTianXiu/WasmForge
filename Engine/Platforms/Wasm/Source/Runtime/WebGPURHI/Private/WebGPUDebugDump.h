// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Read a named GPU buffer back to the log, to compare GPU-side data (GPU Scene
// instances, culling output) with what the CPU wrote.
//
// -WebGPUDumpBuffers turns the tracking on (the buffers' names by handle, executor). Then either
//   -WebGPUDumpBuffer=<name part>:<render frame>[:<offset>[:<bytes>[:<scan>[:<stride>:<row mask>]]]]   (once, at the first submit of that frame or later;
//     several requests separated by ';')
//   r.WebGPU.DumpBuffer <name part> [offset] [bytes [scan]]                     (console, at the next submit)
// With scan > 0 the range may be up to 64 MB and only the 16-byte rows holding a value of magnitude scan or more (or a NaN or
// infinity) are logged, at most 2000 (with a stride and row mask, only the rows (offset % stride) / 16 whose bit is set), after a WEBGPU_DUMP_SCAN summary line (rows checked, rows over, NaN/inf rows, largest).
// Every live buffer whose name contains the part (at most 4) is copied at the end of that submission and logged as
// "WEBGPU_DUMP <name> <handle> frame=<f> +<offset>: <4 floats> | <4 hex words>" per 16 bytes (at most 64 KB a buffer).
//
// Textures (mip 0, slice 0; uncompressed colour formats), the same switch turning tracking on:
//   -WebGPUDumpTexture=<name part>:<render frame>[:<x>:<y>:<w>:<h>[:<step>]]
//   r.WebGPU.DumpTexture <name part> [x y w h [step]]
// The region (default the whole texture) is copied at the end of that submission, and every step-th texel of every
// step-th row is logged: "WEBGPU_DUMPTEX <name> y=<row> x=<x>: <decoded channels> [<hex>]" (32F, 16F and 8-bit unorm
// channels decoded; at most 16 MB copied and 4096 lines a texture).

#pragma once

#include "WebGPUContext.h"

namespace UE::WebGPU
{
	bool BufferDumpsEnabled();

	/** Executor: a created buffer's name and size (no-op unless -WebGPUDumpBuffers) */
	void TrackBuffer(WGPUBuffer Buffer, const FAnsiString& Name, uint64 Size);

	/** Executor: before the handle's release */
	void UntrackBuffer(WGPUBuffer Buffer);

	/** Executor: a tracked buffer's name (empty unless -WebGPUDumpBuffers, or not an RHI buffer: uniform buffers, rings) */
	FString TrackedBufferName(WGPUBuffer Buffer);

	/** Executor: a created texture's name, pixel format and size (no-op unless -WebGPUDumpBuffers) */
	void TrackTexture(WGPUTexture Texture, const FString& Name, EPixelFormat Format, WGPUTextureFormat Created, uint32 Width, uint32 Height, uint32 Samples);

	/** Executor: before the handle's release */
	void UntrackTexture(WGPUTexture Texture);

	/**
	 * Executor: copies [Offset, Offset + Bytes) of a buffer at the end of this submission and logs it under Label (the
	 * windows a traced draw binds: -WebGPUTraceFrame with -WebGPUTraceDump=<texture name part>; at most 1024 a frame)
	 */
	void DumpBufferWindow(WGPUBuffer Source, const FString& Label, uint64 Offset, uint64 Bytes);

	/** Executor, outside a pass: records the copies of the windows asked for so far (the context calls it as each render pass ends) */
	void RecordWindowDumps(WGPUCommandEncoder Encoder);

	/** Executor, before the context's encoder finishes: copies the requested buffers into readback buffers */
	void RecordBufferDumps(WGPUCommandEncoder Encoder);

	/** Executor, after the context's submit: maps them and logs the contents when they land */
	void StartBufferDumps();
}
