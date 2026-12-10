// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIDefinitions.h"
#include "PipelineFileCache.h"

// initguid.h must come before d3d12.h to instantiate CLSIDs (e.g. CLSID_D3D12StateObjectDatabaseFactory).
// Including it here ensures correct GUID instantiation for all translation units that include ASDD3D12Utils.h.
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <initguid.h>
#include <combaseapi.h>
#include <d3d12.h>
#include <d3dx12.h>
#include <dxgi.h>
#include <d3dshadercacheregistration.h>
#include <d3d12compiler.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

namespace ASDTool
{

// Translated D3D12 graphics PSO state. Bridge between FPipelineCacheFileFormatPSO::GraphicsDescriptor
// (write path) and the SQLite-column reconstruction (read path).

struct FD3D12GraphicsPSOState
{
	FD3D12GraphicsPSOState() { FMemory::Memzero(*this); SampleMask = 0xFFFFFFFF; }

	D3D12_BLEND_DESC              BlendDesc;
	D3D12_RASTERIZER_DESC         RasterizerDesc;
	D3D12_DEPTH_STENCIL_DESC1     DepthStencilDesc;
	D3D12_RT_FORMAT_ARRAY         RTFormats;
	DXGI_FORMAT                   DSVFormat;
	DXGI_SAMPLE_DESC              SampleDesc;
	D3D12_PRIMITIVE_TOPOLOGY_TYPE PrimitiveTopologyType;
	uint32                        SampleMask;

	bool operator==(const FD3D12GraphicsPSOState& Other) const
	{
		return FMemory::Memcmp(this, &Other, sizeof(FD3D12GraphicsPSOState)) == 0;
	}
	bool operator!=(const FD3D12GraphicsPSOState& Other) const { return !(*this == Other); }
};

// AppendSubobject: copy a PSO subobject token (type field + payload) into a raw byte buffer.
// CD3DX12_PIPELINE_STATE_STREAM_SUBOBJECT overloads operator& to return &pssInner (payload only),
// so we cast through unsigned char& to get the true object address including the type field.

template<typename SubobjectType>
inline void AppendSubobject(TArray<uint8>& Buffer, const SubobjectType& Subobject)
{
	const int32 Offset = Buffer.AddUninitialized(sizeof(SubobjectType));
	const void* RawAddr = &reinterpret_cast<const unsigned char&>(Subobject);
	FMemory::Memcpy(Buffer.GetData() + Offset, RawAddr, sizeof(SubobjectType));
}

// SemanticName assumption: every D3D12_INPUT_ELEMENT_DESC the SODB pipeline ever writes
// or reads uses this semantic. Hardcoded everywhere this codebase generates input layouts;
// the SODB writer asserts on entry to fail loudly if the assumption is ever broken, and
// the cross-process worker re-stamps it from a process-local literal (since SemanticName
// is a pointer that must be valid in the worker's address space).
inline constexpr const ANSICHAR* kAssumedInputSemanticName = "ATTRIBUTE";

/** Append an INPUT_LAYOUT subobject. InputElements must be in stable storage --
 *  the subobject holds a pointer into the array. */
inline void AppendInputLayoutSubobject(TArray<uint8>& StreamBuffer, const TArray<D3D12_INPUT_ELEMENT_DESC>& InputElements)
{
	if (!InputElements.IsEmpty())
	{
		CD3DX12_PIPELINE_STATE_STREAM_INPUT_LAYOUT Sub;
		Sub = D3D12_INPUT_LAYOUT_DESC{ InputElements.GetData(), (UINT)InputElements.Num() };
		AppendSubobject(StreamBuffer, Sub);
	}
}

/** Translate a pipeline cache graphics descriptor to D3D12 state + input elements.
 *  Pure data mapping, no RHI init. OutInputElements is empty for mesh shader pipelines.
 *  Returns false if the descriptor has neither a VS nor an MS (invalid pipeline). */
bool TranslateGraphicsDescToD3D12(
	const FPipelineCacheFileFormatPSO::GraphicsDescriptor& Desc,
	FD3D12GraphicsPSOState& OutState,
	TArray<D3D12_INPUT_ELEMENT_DESC>& OutInputElements);

/** Assemble a graphics PSO stream from pre-translated D3D12 state and DXBC views.
 *  StageDXBC entries must outlive any D3D12 API call that reads OutStreamBuffer
 *  (the stream's pShaderBytecode tokens point into them).
 *
 *  INPUT_LAYOUT is intentionally NOT appended -- caller must call AppendInputLayoutSubobject
 *  separately once the input element array is in stable storage. For the typical
 *  FSODBEntry case, prefer BuildGraphicsEntryStream which handles both steps. */
bool BuildGraphicsPipelineStateStream(
	const FD3D12GraphicsPSOState& State,
	const void* SerializedRootSigData,
	SIZE_T SerializedRootSigSize,
	const TArrayView<const uint8> StageDXBC[SF_NumGraphicsFrequencies],
	TArray<uint8>& OutStreamBuffer);

/** Assemble a compute PSO stream: [SerializedRootSig?][CS]. CSDXBC must outlive any
 *  D3D12 API call that reads OutStreamBuffer. Pass nullptr/0 for the root sig args
 *  to omit the SerializedRootSig subobject. */
void BuildComputePipelineStateStream(
	const void* SerializedRootSigData,
	SIZE_T SerializedRootSigSize,
	TConstArrayView<uint8> CSDXBC,
	TArray<uint8>& OutStreamBuffer);


/** Iterate subobjects in a PSO stream. Return false from the visitor to stop early.
 *  Stops with a warning on unknown subobject types. */
void ForEachPSOSubobject(
	const TArray<uint8>& StreamBuffer,
	TFunctionRef<bool(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE Type, const void* Payload, SIZE_T PayloadSize)> Visitor);

/** Inverse of BuildGraphicsPipelineStateStream. Returns false if any expected state subobject is missing. */
bool ReadBackGraphicsPSOState(const TArray<uint8>& StreamBuffer, FD3D12GraphicsPSOState& OutState);

// FPSODebugCompiler: compile a PSO stream against a system D3D12 debug device. The debug layer's
// validation errors are far more detailed than the IHV compiler's. Serialized root signatures
// (type 29) are auto-deserialized to live pointers before CreatePipelineState.

class FPSODebugCompiler
{
public:
	FPSODebugCompiler() = default;
	~FPSODebugCompiler();

	bool Init();

	/** Safe to call even if Init() was not called or failed. */
	void Shutdown();

	bool IsReady() const;

	/** Compile a PSO stream. Logs debug-layer messages on failure.
	 *  Label is a human-readable identifier for log output (e.g. PSO key hex string). */
	bool Compile(const TArray<uint8>& StreamBuffer, const FString& Label);

private:
	void FlushInfoQueue(const FString& Label);

	HMODULE             D3D12Module = nullptr;
	HMODULE             DXGIModule  = nullptr;
	ID3D12Device2*      Device      = nullptr;
	ID3D12InfoQueue*    InfoQueue   = nullptr;
};

} // namespace ASDTool
