// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformMemory.h"
#include "RHIDefinitions.h"
#include "SODBFile.h"

namespace ASDTool
{

// Shared-memory SODB layout. Coordinator writes once, workers map read-only.
//
//   +-------------------------------------+ <- SharedBase
//   | FSODBSharedHeader (incl. counters)  |
//   +-------------------------------------+
//   | FSODBSharedDesc[NumEntries]         |
//   +-------------------------------------+
//   | blob region: keys, root sigs, DXBC, |
//   | input elements, graphics state      |
//   +-------------------------------------+
//
// Blob locations are byte offsets relative to SharedBase. Each worker rebuilds the per-PSO
// pipeline state stream into a local scratch buffer on demand, so the shared region holds
// raw materials only and never carries process-specific pointers.

inline constexpr uint32 SODB_SHARED_MAGIC   = 0x42444F53; // 'SODB' little-endian
inline constexpr uint32 SODB_SHARED_VERSION = 3;

// Assumed cache line for false-sharing avoidance on the mutable counters.
inline constexpr uint64 SODB_CACHELINE = 64;

// Bounded -- workers past the cap drop their record but still bump FailedCount, so the
// aggregate total stays correct.
inline constexpr uint32 SODB_MAX_FAILURE_RECORDS = 1024;

// Layout is byte-controlled by explicit padding (_pad0, _pad[11]) and verified by the
// static_asserts at the bottom of this section. No #pragma pack needed.

// Per-failure record written by workers, read by the dispatcher after the queue drains.
struct FSODBSharedFailureRecord
{
	uint32 PSOIndex;   // Index into FSODBSharedDesc[]; matches SODB read order, stable across runs
	int32  HResult;    // The driver-side HRESULT returned by Compiler->CompilePipelineState
};

struct FSODBSharedHeader
{
	// ---- Immutable after producer publish (read-only by workers) ----
	uint32 Magic;            // SODB_SHARED_MAGIC
	uint32 FormatVersion;    // SODB_SHARED_VERSION -- bump on incompatible layout changes
	uint32 NumEntries;
	uint32 _pad0;
	uint64 TotalSize;        // Sanity check vs FSharedMemoryRegion::GetSize()
	uint64 DescTableOffset;  // Where FSODBSharedDesc[NumEntries] starts
	uint64 BlobBaseOffset;   // Start of blob region (descriptors point into it)

	// ---- Mutable counters (read/write by every worker via std::atomic_ref) ----
	// Each on its own cache line to avoid false sharing. Workers fetch_add(1) on NextIndex
	// to claim work; on completion they ++ either CompiledCount or FailedCount.
	alignas(SODB_CACHELINE) uint32 NextIndex;
	alignas(SODB_CACHELINE) uint32 CompiledCount;
	alignas(SODB_CACHELINE) uint32 FailedCount;

	// Workers fetch_add to claim a FailureRecords slot; >= MAX means "full, drop".
	alignas(SODB_CACHELINE) uint32 FailureSlotsClaimed;

	// Inline ring; sits on its own cache line block after the counters.
	alignas(SODB_CACHELINE) FSODBSharedFailureRecord FailureRecords[SODB_MAX_FAILURE_RECORDS];
};

// One descriptor per PSO entry. All offsets are absolute byte offsets from SharedBase.
// 0/0 in an offset/size pair means the corresponding blob is absent for this entry.
struct FSODBSharedDesc
{
	uint32 Version;

	uint32 KeyOffset;
	uint32 KeySize;

	uint32 RootSigOffset;
	uint32 RootSigSize;

	// Per-stage DXBC. Indexed by EShaderFrequency. Compute entries populate SF_Compute only;
	// graphics entries populate VS/PS/GS/MS/AS as relevant.
	uint32 StageDXBCOffset[SF_NumStandardFrequencies];
	uint32 StageDXBCSize[SF_NumStandardFrequencies];

	// Graphics: array of FSODBSharedInputElement (no SemanticName -- worker re-stamps).
	uint32 InputElementOffset;
	uint32 NumInputElements;

	// Graphics: serialized FD3D12GraphicsPSOState (POD). Worker rebuilds the pipeline
	// state stream around it per PSO.
	uint32 GraphicsStateOffset;
	uint32 GraphicsStateSize;        // sizeof(FD3D12GraphicsPSOState) when present, 0 otherwise.

	uint8  bIsGraphics;
	// Tail pad keeps sizeof(FSODBSharedDesc) a multiple of 8. Update if members change.
	uint8  _pad[11];
};

// Pointer-free input element record. SemanticName is always "ATTRIBUTE" and is
// reattached by the worker from a process-local literal.
struct FSODBSharedInputElement
{
	uint32 SemanticIndex;
	uint32 Format;               // DXGI_FORMAT
	uint32 InputSlot;
	uint32 AlignedByteOffset;
	uint32 InputSlotClass;       // D3D12_INPUT_CLASSIFICATION
	uint32 InstanceDataStepRate;
};

static_assert(sizeof(FSODBSharedHeader) % 8 == 0, "FSODBSharedHeader must be 8-byte aligned");
static_assert(sizeof(FSODBSharedDesc) % 8 == 0, "FSODBSharedDesc must be 8-byte aligned");
static_assert(sizeof(FSODBSharedInputElement) == 24, "FSODBSharedInputElement layout must be stable");

// FSODBSharedRegionWriter -- coordinator-side: compute the required size, then serialize
// FSODBEntry[] into a mapped buffer.

class FSODBSharedRegionWriter
{
public:
	/** Compute total bytes needed to serialize the given entries into a shared region. */
	static uint64 ComputeRequiredSize(const TArray<FSODBEntry>& Entries);

	/** Serialize entries into DestBuffer (>= ComputeRequiredSize bytes). False on overflow. */
	static bool Serialize(const TArray<FSODBEntry>& Entries, void* DestBuffer, uint64 DestSize);
};

// FSODBSharedView -- worker-side: thin read-only wrapper. Use BuildStreamForCompile to
// assemble a per-PSO stream into a worker-local scratch buffer just before the
// CompilePipelineState call.

class FSODBSharedView
{
public:
	FSODBSharedView() = default;

	/** Bind to an already-mapped region. Validates header magic + version. Returns false on bad data. */
	bool Open(void* MappedBase, uint64 MappedSize);

	int32 Num() const { return Header ? (int32)Header->NumEntries : 0; }

	/**
	 * Build a D3D12 pipeline state stream for entry [Index] into OutScratch (graphics:
	 * INPUT_LAYOUT points into OutInputElements). Both buffers must outlive the caller's
	 * CompilePipelineState call -- typical pattern reuses them across the compile loop.
	 * Also fills GroupKey via OutKeyData/OutKeySize (pointer into shared region).
	 * Returns false if the entry is malformed (missing required blobs).
	 */
	bool BuildStreamForCompile(
		int32 Index,
		TArray<uint8>& OutScratch,
		TArray<D3D12_INPUT_ELEMENT_DESC>& OutInputElements,
		const uint8*& OutKeyData,
		uint32& OutKeySize,
		uint32& OutVersion) const;

	// ---- Atomic dispatch counters (lock-free across worker processes) ----

	/** Atomically claim the next PSO index. Returns -1 once the queue is exhausted. */
	int32 ClaimNextIndex();

	/** Increment shared compiled / failed counters. */
	void IncrementCompiled();
	void IncrementFailed();

	/** Read shared progress counters (coordinator polls these). */
	uint32 GetCompiledCount() const;
	uint32 GetFailedCount()   const;

	/** Record a per-PSO failure. Bounded by SODB_MAX_FAILURE_RECORDS; pair with
	 *  IncrementFailed() so the aggregate count stays correct on overflow. */
	void RecordFailure(uint32 PSOIndex, int32 HResult);

	/** Bounded failure list. Compare returned count to GetFailedCount() to detect overflow. */
	uint32 GetFailureRecords(TArray<FSODBSharedFailureRecord>& OutRecords) const;

private:
	uint8*                         Base = nullptr;
	uint64                         Size = 0;
	FSODBSharedHeader*             Header = nullptr;
	const FSODBSharedDesc*         Descs = nullptr;
};

};
