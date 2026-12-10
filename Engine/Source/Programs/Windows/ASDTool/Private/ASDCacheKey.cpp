// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDCacheKey.h"

#include "ASDToolCommands.h"  
#include "ASDToolUtil.h"      
#include "SODBFile.h"         
#include "PSDBFile.h"  
#include "ASDCompileJobList.h"

#include "DerivedDataCacheKey.h"

#include "Hash/Blake3.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "RHIDefinitions.h"  

#include "DerivedDataCacheRecord.h"
#include "DerivedDataValue.h"
#include "DerivedDataValueId.h"
#include "Serialization/CompactBinaryWriter.h"
#include "Serialization/CompactBinary.h"
#include "Memory/SharedBuffer.h"

namespace ASDTool
{
	
/** Cache record layout version. Bump to invalidate all prior records. */
static constexpr uint32 kASDCacheFormatVersion = 2;

static const UE::DerivedData::FCacheBucket& GetASDCacheBucket()
{
	static const UE::DerivedData::FCacheBucket Bucket(ANSITEXTVIEW("ASDPSDBCache"));
	return Bucket;
}

/** Length-prefixed update -- prevents "AB"+"C" colliding with "A"+"BC". */
static void UpdateLenBytes(FBlake3& Hasher, const void* Data, int64 Size)
{
	const uint64 Len = (uint64)Size;
	Hasher.Update(&Len, sizeof(Len));
	if (Size > 0)
	{
		Hasher.Update(Data, Size);
	}
}

template<typename T>
static void UpdatePOD(FBlake3& Hasher, const T& Value)
{
	Hasher.Update(&Value, sizeof(T));
}

/** Hash entire file contents. Returns FIoHash{} on failure. */
static FIoHash HashFileBytes(const FString& FilePath)
{
	TArray<uint8> FileBytes;
	if (!FFileHelper::LoadFileToArray(FileBytes, *FilePath))
	{
		UE_LOG(LogASDTool, Warning, TEXT("ASDCacheKey: failed to load '%ls' for hashing"), *FilePath);
		return FIoHash();
	}

	FBlake3 Hasher;
	Hasher.Update(FileBytes.GetData(), FileBytes.Num());
	return FIoHash(Hasher.Finalize());
}

static const UE::DerivedData::FValueId& GetPsoValueSeed()
{
	static const UE::DerivedData::FValueId Seed = UE::DerivedData::FValueId::FromName(FUtf8StringView("PsoValue"));
	return Seed;
}

static FIoHash ComputePSODescHash(const FSODBEntry& Entry)
{
	FBlake3 Hasher;

	UpdateLenBytes(Hasher, Entry.Key.GetData(), Entry.Key.Num());
	UpdatePOD(Hasher, Entry.Version);
	UpdatePOD(Hasher, Entry.bIsGraphics);
	UpdateLenBytes(Hasher, Entry.RootSigData.GetData(), Entry.RootSigData.Num());
	for (int32 Stage = 0; Stage < SF_NumStandardFrequencies; ++Stage)
	{
		const TArray<uint8>& Bytes = Entry.StageDXBC[Stage];
		UpdateLenBytes(Hasher, Bytes.GetData(), Bytes.Num());
	}

	// Entry.StreamData is intentionally NOT hashed: it carries raw heap pointers via
	// CD3DX12_PIPELINE_STATE_STREAM_* subobjects (pShaderBytecode / pSerializedRootSig /
	// pInputElementDescs). We hash the source-of-truth inputs directly instead. 

	if (Entry.bIsGraphics)
	{
		// Hash a zeroed-then-member-assigned copy so interior struct padding can't perturb the
		// cache key. FD3D12GraphicsPSOState's ctor already memzeros, but copying into a fresh
		// (ctor-zeroed) temporary keeps the key stable even if a future instance is built
		// without that ctor. Matches operator==, which compares the full byte image.
		FD3D12GraphicsPSOState SanitizedState;
		SanitizedState = Entry.GraphicsState;
		UpdatePOD(Hasher, SanitizedState);

		// D3D12_INPUT_ELEMENT_DESC has a SemanticName LPCSTR which is always
		// kAssumedInputSemanticName ("ATTRIBUTE") in this codebase, so we skip it and hash
		// only the non-pointer fields per element.
		const uint64 NumElements = (uint64)Entry.InputElements.Num();
		Hasher.Update(&NumElements, sizeof(NumElements));
		for (const D3D12_INPUT_ELEMENT_DESC& Elem : Entry.InputElements)
		{
			UpdatePOD(Hasher, Elem.SemanticIndex);
			UpdatePOD(Hasher, Elem.Format);
			UpdatePOD(Hasher, Elem.InputSlot);
			UpdatePOD(Hasher, Elem.AlignedByteOffset);
			UpdatePOD(Hasher, Elem.InputSlotClass);
			UpdatePOD(Hasher, Elem.InstanceDataStepRate);
		}
	}

	return FIoHash(Hasher.Finalize());
}

FIoHash ComputeGlobalInputHash(
	const ASDCore::FASDCompileJobCommon& Common,
	const ASDCore::FASDCompileJobItem&   Job)
{
	FBlake3 Hasher;

	const FAnsiStringView Magic = "ASD_PSDB_v1";
	UpdateLenBytes(Hasher, Magic.GetData(), Magic.Len());
	UpdatePOD(Hasher, kASDCacheFormatVersion);

	// Identity strings. Redundant with the DLL hashes below for collision avoidance, but cheap
	// and make miss diagnosis easier in cross-IHV runs.
	auto MixString = [&](const FString& S)
	{
		auto Utf8 = StringCast<UTF8CHAR>(*S);
		UpdateLenBytes(Hasher, Utf8.Get(), Utf8.Length());
	};
	MixString(Job.IHV);
	MixString(Job.AdapterFamily);
	MixString(Job.CompilerVersion);
	UpdatePOD(Hasher, Job.ABI);

	// Hash DLL bytes, not paths -- same path can host different content after a re-sync.
	if (Job.PluginDLL.IsEmpty())
	{
		UE_LOG(LogASDTool, Warning, TEXT("ASDCacheKey: Job.PluginDLL is empty"));
		return FIoHash();
	}
	const FIoHash PluginDllHash = HashFileBytes(Job.PluginDLL);
	if (PluginDllHash.IsZero())
	{
		return FIoHash();
	}
	Hasher.Update(&PluginDllHash, sizeof(PluginDllHash));

	const FString CompilerDll = FindAgilitySDKFile(TEXT("D3D12StateObjectCompiler.dll"));
	if (CompilerDll.IsEmpty())
	{
		UE_LOG(LogASDTool, Warning, TEXT("ASDCacheKey: D3D12StateObjectCompiler.dll not found"));
		return FIoHash();
	}
	const FIoHash CompilerDllHash = HashFileBytes(CompilerDll);
	if (CompilerDllHash.IsZero())
	{
		return FIoHash();
	}
	Hasher.Update(&CompilerDllHash, sizeof(CompilerDllHash));

	return FIoHash(Hasher.Finalize());
}


UE::DerivedData::FCacheKey ComposePSODecCacheKey(const FIoHash& GlobalInputHash, const FSODBEntry& Entry)
{
	const FIoHash PsoHash = ComputePSODescHash(Entry);

	// Length-prefixed combine so a future third input class can't collide with current keys.
	FBlake3 Hasher;
	UpdateLenBytes(Hasher, &GlobalInputHash, sizeof(GlobalInputHash));
	UpdateLenBytes(Hasher, &PsoHash,     	 sizeof(PsoHash));

	UE::DerivedData::FCacheKey Key;
	Key.Bucket = GetASDCacheBucket();
	Key.Hash   = FIoHash(Hasher.Finalize());
	return Key;
}

// Precondition: Pso.ValueKeys/Types/Values must be the same length. DecodeCacheRecord rejects
// records that violate this, so callers must filter mismatched entries before building a record
// (ReadShardsAndBuildPuts does). Not asserted here to keep this builder side-effect-free.
UE::DerivedData::FCacheRecord BuildCacheRecord(
	const UE::DerivedData::FCacheKey& Key,
	const FPSDBEntry&              Pso)
{
	using namespace UE::DerivedData;

	FCbWriter Meta;
	Meta.BeginObject();
	Meta.AddInteger("FormatVersion", (uint64)kASDCacheFormatVersion);
	Meta.AddBinary("GroupKey", Pso.GroupKey.GetData(), (uint64)Pso.GroupKey.Num());
	Meta.AddInteger("GroupVersion", (uint64)Pso.GroupVersion);

	Meta.BeginArray("ValueKeys");
	for (const TArray<uint8>& Vk : Pso.ValueKeys)
	{
		Meta.AddBinary(Vk.GetData(), (uint64)Vk.Num());
	}
	Meta.EndArray();

	Meta.BeginArray("Types");
	for (const D3D12_COMPILER_VALUE_TYPE T : Pso.Types)
	{
		Meta.AddInteger((uint64)T);
	}
	Meta.EndArray();
	Meta.EndObject();

	FCacheRecordBuilder Builder(Key);
	Builder.SetMeta(Meta.Save().AsObject());

	const FValueId& Seed = GetPsoValueSeed();
	for (int32 i = 0; i < Pso.Values.Num(); ++i)
	{
		// Clone -- the builder needs an owning FSharedBuffer for its async Oodle pass.
		const FSharedBuffer ValueData = FSharedBuffer::Clone(Pso.Values[i].GetData(), (uint64)Pso.Values[i].Num());
		Builder.AddValue(Seed.MakeIndexed(i), ValueData);
	}

	return Builder.Build();
}

bool DecodeCacheRecord(
	const UE::DerivedData::FCacheRecord& Record,
	FPSDBEntry&                       OutPso)
{
	using namespace UE::DerivedData;

	OutPso = FPSDBEntry{};

	const FCbObject& Meta = Record.GetMeta();
	if (!Meta)
	{
		UE_LOG(LogASDTool, Warning, TEXT("DecodeCacheRecord: missing meta"));
		return false;
	}

	const uint64 FormatVersion = Meta["FormatVersion"].AsUInt64(0);
	if (FormatVersion != kASDCacheFormatVersion)
	{
		UE_LOG(LogASDTool, Warning,
			TEXT("DecodeCacheRecord: FormatVersion mismatch (stored=%llu, current=%u) -- treating as miss"),
			FormatVersion, kASDCacheFormatVersion);
		return false;
	}

	{
		const FMemoryView Mv = Meta["GroupKey"].AsBinaryView();
		OutPso.GroupKey.SetNumUninitialized((int32)Mv.GetSize());
		FMemory::Memcpy(OutPso.GroupKey.GetData(), Mv.GetData(), Mv.GetSize());
	}
	OutPso.GroupVersion = (uint32)Meta["GroupVersion"].AsUInt64(0);

	for (FCbFieldView Vk : Meta["ValueKeys"])
	{
		const FMemoryView Mv = Vk.AsBinaryView();
		TArray<uint8>& K = OutPso.ValueKeys.AddDefaulted_GetRef();
		K.SetNumUninitialized((int32)Mv.GetSize());
		FMemory::Memcpy(K.GetData(), Mv.GetData(), Mv.GetSize());
	}

	for (FCbFieldView T : Meta["Types"])
	{
		OutPso.Types.Add((D3D12_COMPILER_VALUE_TYPE)T.AsUInt64(0));
	}

	const TConstArrayView<FValueWithId> Values = Record.GetValues();
	OutPso.Values.Reserve(Values.Num());
	for (const FValueWithId& V : Values)
	{
		if (!V.HasData())
		{
			UE_LOG(LogASDTool, Warning, TEXT("DecodeCacheRecord: value has no data (fetched with SkipData?)"));
			return false;
		}
		FSharedBuffer Raw = V.GetData().Decompress();
		if (Raw.GetSize() > (uint64)MAX_int32)
		{
			UE_LOG(LogASDTool, Warning,
				TEXT("DecodeCacheRecord: value too large for a TArray (%llu bytes) -- treating as miss"),
				(unsigned long long)Raw.GetSize());
			return false;
		}
		TArray<uint8>& Bytes = OutPso.Values.AddDefaulted_GetRef();
		Bytes.SetNumUninitialized((int32)Raw.GetSize());
		FMemory::Memcpy(Bytes.GetData(), Raw.GetData(), Raw.GetSize());
	}

	if (OutPso.ValueKeys.Num() != OutPso.Types.Num() || OutPso.Types.Num() != OutPso.Values.Num())
	{
		UE_LOG(LogASDTool, Warning,
			TEXT("DecodeCacheRecord: array length mismatch (vk=%d types=%d values=%d)"),
			OutPso.ValueKeys.Num(), OutPso.Types.Num(), OutPso.Values.Num());
		return false;
	}

	return true;
}

} // namespace ASDTool
