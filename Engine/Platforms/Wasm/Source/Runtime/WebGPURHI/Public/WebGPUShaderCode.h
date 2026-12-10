// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The shader container of SF_WEBGPU_ES3_1, written by ShaderFormatWGSL (and
// by WebGPUHello's hand-written test shaders) and read by the WebGPU RHI. No dependency on webgpu.h, so the editor-side shader
// format can include it.
//
// Layout: FWebGPUShaderHeader, NumBindings x FWebGPUShaderBinding, NumVertexInputs x FWebGPUVertexInput, the entry point
// (EntryPointLength bytes, no terminator), the WGSL text (CodeLength bytes, no terminator), the serialized FShaderResourceTable
// (ResourceTableLength bytes; empty for hand-written test shaders). A compute shader with Pad[2] == 2 has a second container
// right after that, the same shader gathered down to Pad[1] storage buffers per stage, for devices with fewer than 16.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"

enum class EWebGPUShaderStage : uint8
{
	Vertex = 0,
	Pixel = 1,
	Compute = 2,
};

enum class EWebGPUBindingKind : uint8
{
	UniformBuffer = 0,      // UEIndex: the uniform buffer index (0 = packed globals when bPackedGlobals)
	Sampler = 1,            // UEIndex: the sampler index
	ComparisonSampler = 2,
	SampledTexture = 3,     // UEIndex: the texture or SRV index
	StorageBufferRead = 4,  // UEIndex: the SRV index
	StorageBuffer = 5,      // UEIndex: the UAV index
	StorageTexture = 6,     // UEIndex: the UAV index
	// A compute stage with more storage buffers than WebGPU binds per stage (ShaderFormatWGSL's GatherReadOnlyStorageBuffers):
	StorageBufferGathered = 7, // UEIndex: the SRV index; not in the layout: read through the stage's gather binding, UniformSize: its slot there
	StorageBufferGather = 8,   // the gather binding (read-only storage): a header of (word offset, word count) per slot, then the arrays; UniformSize: the slot count
};

enum class EWebGPUTextureDim : uint8
{
	D1 = 0,
	D2 = 1,
	D2Array = 2,
	Cube = 3,
	CubeArray = 4,
	D3 = 5,
};

enum class EWebGPUSampleType : uint8
{
	Float = 0,
	UnfilterableFloat = 1,
	Depth = 2,
	Sint = 3,
	Uint = 4,
};

struct FWebGPUShaderBinding
{
	uint8 Group = 0;
	uint8 Binding = 0;
	EWebGPUBindingKind Kind = EWebGPUBindingKind::UniformBuffer;
	EWebGPUTextureDim Dimension = EWebGPUTextureDim::D2;
	EWebGPUSampleType SampleType = EWebGPUSampleType::Float;
	uint8 bMultisampled = 0;      // sampled textures; for a storage texture its access: 0 write, 1 read, 2 read_write
	uint8 bPackedGlobals = 0;     // the loose-parameter buffer of the stage
	uint8 bStaticSlot = 0;        // UEIndex is a static uniform buffer slot
	uint16 UEIndex = 0;
	uint16 StorageFormat = 0;     // EPixelFormat of a storage texture (0 = deferred to bind time)
	uint32 UniformSize = 0;       // bytes, for uniform buffers; the slot or slot count for the gather kinds
};
static_assert(sizeof(FWebGPUShaderBinding) == 16);

struct FWebGPUVertexInput
{
	uint8 Location = 0;     // @location(n) == UE vertex attribute index
	uint8 ComponentType = 0; // 0 float, 1 sint, 2 uint
	uint8 NumComponents = 4;
	uint8 Pad = 0;
};
static_assert(sizeof(FWebGPUVertexInput) == 4);

struct FWebGPUShaderHeader
{
	static constexpr uint32 MagicValue = 0x4C534757; // "WGSL"
	static constexpr uint32 CurrentVersion = 2;

	uint32 Magic = MagicValue;
	uint32 Version = CurrentVersion;
	EWebGPUShaderStage Stage = EWebGPUShaderStage::Vertex;
	uint8 Pad[3] = {};
	uint32 NumBindings = 0;
	uint32 NumVertexInputs = 0;
	uint32 WorkgroupSize[3] = { 1, 1, 1 };
	uint32 EntryPointLength = 0;
	uint32 CodeLength = 0;
	uint32 ResourceTableLength = 0;
};
static_assert(sizeof(FWebGPUShaderHeader) == 44);

/** A parsed container: views into the code bytes (valid while they live) */
struct FWebGPUShaderCodeView
{
	const FWebGPUShaderHeader* Header = nullptr;
	TConstArrayView<FWebGPUShaderBinding> Bindings;
	TConstArrayView<FWebGPUVertexInput> VertexInputs;
	FAnsiStringView EntryPoint;
	FAnsiStringView Code;
	TConstArrayView<uint8> ResourceTable;

	bool Parse(TConstArrayView<uint8> Bytes)
	{
		if (Bytes.Num() < (int32)sizeof(FWebGPUShaderHeader))
		{
			return false;
		}
		Header = reinterpret_cast<const FWebGPUShaderHeader*>(Bytes.GetData());
		if (Header->Magic != FWebGPUShaderHeader::MagicValue || Header->Version != FWebGPUShaderHeader::CurrentVersion)
		{
			return false;
		}
		const uint64 Needed = sizeof(FWebGPUShaderHeader) + uint64(Header->NumBindings) * sizeof(FWebGPUShaderBinding)
			+ uint64(Header->NumVertexInputs) * sizeof(FWebGPUVertexInput) + Header->EntryPointLength + Header->CodeLength + Header->ResourceTableLength;
		if (Needed > uint64(Bytes.Num()))
		{
			return false;
		}
		const uint8* Cursor = Bytes.GetData() + sizeof(FWebGPUShaderHeader);
		Bindings = MakeArrayView(reinterpret_cast<const FWebGPUShaderBinding*>(Cursor), Header->NumBindings);
		Cursor += Header->NumBindings * sizeof(FWebGPUShaderBinding);
		VertexInputs = MakeArrayView(reinterpret_cast<const FWebGPUVertexInput*>(Cursor), Header->NumVertexInputs);
		Cursor += Header->NumVertexInputs * sizeof(FWebGPUVertexInput);
		EntryPoint = FAnsiStringView(reinterpret_cast<const ANSICHAR*>(Cursor), Header->EntryPointLength);
		Cursor += Header->EntryPointLength;
		Code = FAnsiStringView(reinterpret_cast<const ANSICHAR*>(Cursor), Header->CodeLength);
		Cursor += Header->CodeLength;
		ResourceTable = MakeArrayView(Cursor, Header->ResourceTableLength);
		return true;
	}
};

/**
 * The optional data key (a byte of FShaderCode's trailer, as EShaderOptionalDataKey; none of the engine's keys) of a shader
 * whose device-scope barriers (DeviceMemoryBarrier, AllMemoryBarrier and their WithGroupSync forms) ShaderFormatWGSL wrote at
 * workgroup scope: WGSL has no barrier across workgroups. The value, a terminated string, is WebGPUFormatNarrowedBarriers's.
 * It is part of the compiled code, so it is kept whether the shader was compiled or came from the shader cache or the DDC
 * (both keep a compile's code but not its messages), and the WebGPU RHI names such a shader when it creates it.
 */
static constexpr uint8 WebGPUNarrowedBarriersOptionalDataKey = uint8('w');

/** The value under WebGPUNarrowedBarriersOptionalDataKey: "<virtual source file>|<entry point>|<barriers narrowed>" */
inline FString WebGPUFormatNarrowedBarriers(FStringView SourceFile, FStringView EntryPoint, int32 Count)
{
	return FString::Printf(TEXT("%.*s|%.*s|%d"), SourceFile.Len(), SourceFile.GetData(), EntryPoint.Len(), EntryPoint.GetData(), Count);
}

/** Splits a WebGPUFormatNarrowedBarriers value into the shader ("<virtual source file>|<entry point>") and the count */
inline bool WebGPUParseNarrowedBarriers(FAnsiStringView Value, FString& OutShader, int32& OutCount)
{
	int32 Bar = INDEX_NONE;
	if (!Value.FindLastChar('|', Bar) || Bar == 0)
	{
		return false;
	}
	OutShader = FString(Value.Left(Bar));
	OutCount = FCString::Atoi(*FString(Value.RightChop(Bar + 1)));
	return OutCount > 0;
}

/** Writes a container (used by the shader format and by test programs) */
inline TArray<uint8> WebGPUWriteShaderCode(EWebGPUShaderStage Stage, TConstArrayView<FWebGPUShaderBinding> Bindings,
	TConstArrayView<FWebGPUVertexInput> VertexInputs, FAnsiStringView EntryPoint, FAnsiStringView Code,
	const uint32 (&WorkgroupSize)[3] = { 1, 1, 1 }, TConstArrayView<uint8> ResourceTable = {})
{
	FWebGPUShaderHeader Header;
	Header.Stage = Stage;
	Header.NumBindings = Bindings.Num();
	Header.NumVertexInputs = VertexInputs.Num();
	Header.WorkgroupSize[0] = WorkgroupSize[0];
	Header.WorkgroupSize[1] = WorkgroupSize[1];
	Header.WorkgroupSize[2] = WorkgroupSize[2];
	Header.EntryPointLength = EntryPoint.Len();
	Header.CodeLength = Code.Len();
	Header.ResourceTableLength = ResourceTable.Num();
	TArray<uint8> Out;
	Out.Append(reinterpret_cast<const uint8*>(&Header), sizeof(Header));
	Out.Append(reinterpret_cast<const uint8*>(Bindings.GetData()), Bindings.Num() * sizeof(FWebGPUShaderBinding));
	Out.Append(reinterpret_cast<const uint8*>(VertexInputs.GetData()), VertexInputs.Num() * sizeof(FWebGPUVertexInput));
	Out.Append(reinterpret_cast<const uint8*>(EntryPoint.GetData()), EntryPoint.Len());
	Out.Append(reinterpret_cast<const uint8*>(Code.GetData()), Code.Len());
	Out.Append(ResourceTable.GetData(), ResourceTable.Num());
	return Out;
}
