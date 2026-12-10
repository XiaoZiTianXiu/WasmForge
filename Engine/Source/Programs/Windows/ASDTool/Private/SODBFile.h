// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ASDToolCommands.h"
#include "ASDD3D12Utils.h"
#include "ShaderCodeArchive.h"

namespace ASDTool
{

//--------------------------------------------------------------------------------------------------
// FSODBEntry  -- A single PSO entry from an SODB, shared between generation and compilation.
//--------------------------------------------------------------------------------------------------

struct FSODBEntry
{
	FSODBEntry() = default;

	/** Construct an entry with Key set from Hash and Version initialized.
	 *  Caller still needs to populate StageDXBC, StreamData, etc. */
	explicit FSODBEntry(const FShaderHash& Hash, uint32 InVersion = 0)
	{
		SetKeyFromHash(Hash);
		Version = InVersion;
	}

	TArray<uint8> Key;           // Opaque PSO key -- 8 bytes (FShaderHash is FXxHash64, stored big-endian via ToByteArray)
	uint32 Version = 0;
	TArray<uint8> StreamData;    // Owns the pipeline state stream memory

	// Whether this is a graphics PSO (vs compute)
	bool bIsGraphics = false;

	// Per-stage raw DXBC 
	TArray<uint8> StageDXBC[SF_NumStandardFrequencies];

	TArray<uint8> RootSigData;             // Serialized root signature bytes (populated by SQLite read)
	TRefCountPtr<ID3DBlob> RootSigBlob;    // Serialized root signature as ID3DBlob (populated by GenerateSODB)

	// Owned storage for the D3D12_INPUT_ELEMENT_DESC array that the INPUT_LAYOUT subobject in StreamData
	// points into. Must remain alive alongside StreamData for the duration of any D3D12 API call.
	TArray<D3D12_INPUT_ELEMENT_DESC> InputElements;

	// Pointer-free POD struct holding the rest of the graphics state (blend, rasterizer,
	// depth-stencil, RT formats, DSV format, sample desc/mask, primitive topology). Populated
	// for graphics entries only; zeroed for compute. Used by the shared-memory writer to
	// publish state that workers reconstruct into a per-PSO stream on demand.
	FD3D12GraphicsPSOState GraphicsState = {};

	/** Get a D3D12_PIPELINE_STATE_STREAM_DESC pointing into StreamData. */
	D3D12_PIPELINE_STATE_STREAM_DESC GetDesc() const
	{
		D3D12_PIPELINE_STATE_STREAM_DESC Desc = {};
		Desc.SizeInBytes = StreamData.Num();
		Desc.pPipelineStateSubobjectStream = const_cast<uint8*>(StreamData.GetData());
		return Desc;
	}

	/** Set Key from an FShaderHash (8-byte FXxHash64, big-endian byte order via ToByteArray). */
	void SetKeyFromHash(const FShaderHash& Hash)
	{
		uint8 KeyBytes[sizeof(uint64)];
		Hash.ToByteArray(KeyBytes);
		Key.SetNumUninitialized(sizeof(KeyBytes));
		FMemory::Memcpy(Key.GetData(), KeyBytes, sizeof(KeyBytes));
	}

	/** Reconstruct the FShaderHash from the 8-byte Key. Inverse of SetKeyFromHash. */
	FShaderHash GetKeyAsHash() const
	{
		checkf(Key.Num() == sizeof(uint64), TEXT("FSODBEntry::Key must be 8 bytes (got %d)"), Key.Num());
		uint8 KeyBytes[sizeof(uint64)];
		FMemory::Memcpy(KeyBytes, Key.GetData(), sizeof(KeyBytes));
		return FShaderHash::FromByteArray(KeyBytes);
	}
};

//--------------------------------------------------------------------------------------------------
// FSODBGroup
// One per output .sodb file. Collects FSODBEntry instances during PSO collection phases, then
// writes them all in a single batch when WriteSODBFiles is called.
// WantedHashes (from SHK files) defines which compute shaders belong to this group for routing.
// All public methods are thread-safe.
//--------------------------------------------------------------------------------------------------

struct FSODBGroup
{
	FString Name;
	TSet<FShaderHash> WantedHashes;
	TSet<FShaderHash> WrittenHashes;
	FRWLock WrittenLock;
	int32 NumFailed = 0;
	volatile int64 TotalDXILBytes = 0;

	/** Batch-collected entries -- written by WriteSODBFiles. */
	TArray<FSODBEntry> CollectedEntries;
	FCriticalSection EntriesLock;

	/** Check if this group wants the hash. No lock needed -- WantedHashes is immutable after SetupGroups. */
	bool Contains(const FShaderHash& Hash) const;

	/** Dedup the entry's hash, accumulate stats, and add to CollectedEntries. Thread-safe. */
	bool AddEntry(FSODBEntry&& Entry);

private:
	/** Returns true if this is the first time we've seen this hash. Thread-safe. */
	bool DeduplicateAndMark(const FShaderHash& Hash);
};

//--------------------------------------------------------------------------------------------------
// FSODBFactory  -- Loads D3D12Core.dll once, creates ID3D12StateObjectDatabase instances.
// Implementation in SODBFile.cpp.
//--------------------------------------------------------------------------------------------------

class FSODBFactory
{
public:
	~FSODBFactory();

	bool Initialize();
	ID3D12StateObjectDatabase* CreateDatabase(const FString& OutputPath);

private:
	HMODULE D3D12Module = nullptr;
	ID3D12StateObjectDatabaseFactory* Factory = nullptr;
};

//--------------------------------------------------------------------------------------------------
// ESODBOpenMode  -- Whether to open an SODB for reading or writing.
//--------------------------------------------------------------------------------------------------

enum class ESODBOpenMode : uint8
{
	Read,
	Write
};

//--------------------------------------------------------------------------------------------------
// ISODBFile  -- Abstract interface for reading/writing SODB files.
//--------------------------------------------------------------------------------------------------

class ISODBFile
{
public:
	virtual ~ISODBFile() = default;

	/** Open an SODB file for reading or writing. */
	virtual bool Open(const FString& Path, ESODBOpenMode Mode) = 0;

	/** Set application metadata. */
	virtual void SetApplicationDesc(const D3D12_APPLICATION_DESC& AppDesc) = 0;

	/** Write all entries to the SODB. */
	virtual bool WriteEntries(const TArray<FSODBEntry>& Entries) = 0;

	/** Read all entries from the SODB. */
	virtual bool ReadEntries(TArray<FSODBEntry>& OutEntries) = 0;

	/** Close/finalize the database. */
	virtual void Close() = 0;

	/** Get timing stats in seconds. */
	virtual double GetWriteTimeSeconds() const = 0;
};

//--------------------------------------------------------------------------------------------------
// FD3D12SODBFile  -- Writes/reads via ID3D12StateObjectDatabase API (official).
// Writes a key manifest file (.keys) alongside the SODB for enumeration.
//--------------------------------------------------------------------------------------------------

class FD3D12SODBFile : public ISODBFile
{
public:
	~FD3D12SODBFile();

	/** Set the factory to use. Must be called before Open(). */
	void SetFactory(FSODBFactory* InFactory) { Factory = InFactory; }

	virtual bool Open(const FString& Path, ESODBOpenMode Mode) override;
	virtual void SetApplicationDesc(const D3D12_APPLICATION_DESC& AppDesc) override;
	virtual bool WriteEntries(const TArray<FSODBEntry>& Entries) override;
	virtual bool ReadEntries(TArray<FSODBEntry>& OutEntries) override;
	virtual void Close() override;
	virtual double GetWriteTimeSeconds() const override;

private:
	FSODBFactory* Factory = nullptr;
	ID3D12StateObjectDatabase* Database = nullptr;
	FString FilePath;
	volatile int64 WriteCycles = 0;
};

//--------------------------------------------------------------------------------------------------
// Helpers
//--------------------------------------------------------------------------------------------------

/** Read PSO entries from an SODB via direct SQLite. Compressed SODBs are decompressed in
 *  place first; idempotent across re-runs. */
bool ReadSODBEntries(const FString& SODBPath, TArray<FSODBEntry>& OutEntries);

/** Verify that every shader subobject in Entry.StreamData has pShaderBytecode pointing into
 *  the matching Entry.StageDXBC[stage] buffer. Compiled out in shipping (DO_CHECK).
 *  Use to catch lifetime bugs where the stream was built referencing buffers other than the entry's. */
void CheckEntryStreamPointers(const FSODBEntry& Entry);

/** Build the StreamData for a compute FSODBEntry. */
void BuildComputeEntryStream(FSODBEntry& Entry, ID3DBlob* RootSigBlob);

/** Build the StreamData for a graphics FSODBEntry. */
bool BuildGraphicsEntryStream(FSODBEntry& Entry, ID3DBlob* RootSigBlob);


};