// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Standalone Program target that force-compiles shaders with NVIDIA Aftermath 
// shader debug-info enabled, so the driver emits matching .nvdbg files that
// pair with Aftermath GPU crash dumps in NSight Graphics.

#include "RequiredProgramMainCPPInclude.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHIDefinitions.h"
#include "ShaderCodeArchive.h"
#include "Templates/UniquePtr.h"
#include "NvdbgGeneratorShaderUtils.h"

#include "D3D12ShaderUtils.h"
#include "D3D12ThirdParty.h"
THIRD_PARTY_INCLUDES_START
#include "GFSDK_Aftermath.h"
#include "GFSDK_Aftermath_GpuCrashDump.h"
#include "GFSDK_Aftermath_GpuCrashDumpDecoding.h"
THIRD_PARTY_INCLUDES_END

#include "UnrealAgilitySDKLink.inl"

DEFINE_LOG_CATEGORY(LogNvdbgGenerator);

IMPLEMENT_APPLICATION(NvdbgGenerator, "NvdbgGenerator");

namespace
{
	struct FGeneratorOptions
	{
		FString ShaderCodeDir;
		FString OutputDir;
		TArray<FString> ShaderHashes;
	};

	struct FIndexedShader
	{
		FString          ArchivePath;
		int32            ShaderIndex = INDEX_NONE;
		int64            ArchiveDataOffset = 0;
		uint32           CompressedSize = 0;
		uint32           UncompressedSize = 0;
		bool             bCompressed = false;
		EShaderFrequency Frequency = SF_NumFrequencies;
		FString          PdbHashHex;
	};

	using FPdbIndex = TMap<FString, TArray<FIndexedShader>>;

	bool LoadBytecode(const FIndexedShader& Shader, TArray<uint8>& OutBlob)
	{
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Shader.ArchivePath));
		if (!Reader)
		{
			return false;
		}
		Reader->Seek(Shader.ArchiveDataOffset);

		if (!Shader.bCompressed)
		{
			OutBlob.SetNumUninitialized(Shader.UncompressedSize, EAllowShrinking::No);
			Reader->Serialize(OutBlob.GetData(), Shader.UncompressedSize);
			return !Reader->IsError();
		}

		TArray<uint8> Compressed;
		Compressed.SetNumUninitialized(Shader.CompressedSize, EAllowShrinking::No);
		Reader->Serialize(Compressed.GetData(), Shader.CompressedSize);
		if (Reader->IsError())
		{
			return false;
		}
		OutBlob.SetNumUninitialized(Shader.UncompressedSize, EAllowShrinking::No);
		ShaderCodeArchive::DecompressShaderWithOodle(
			OutBlob.GetData(), Shader.UncompressedSize,
			Compressed.GetData(), Shader.CompressedSize);
		return true;
	}

	bool IndexArchive(const FString& Path, FPdbIndex& InOutIndex, int64& OutShadersAdded)
	{
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path));
		if (!Reader)
		{
			UE_LOGF(LogNvdbgGenerator, Error, "Failed to open '%ls'", *Path);
			return false;
		}

		if (!FSerializedShaderArchive::SerializeHeaderVersion(*Reader))
		{
			UE_LOGF(LogNvdbgGenerator, Error, "%ls: version mismatch", *Path);
			return false;
		}

		FSerializedShaderArchive Serialized;
		*Reader << Serialized;
		if (Reader->IsError())
		{
			UE_LOGF(LogNvdbgGenerator, Error, "%ls: index deserialize failed", *Path);
			return false;
		}

		const int64 HeaderEnd = Reader->Tell();

		TArray<uint8> CompressedScratch;
		TArray<uint8> Decompressed;
		int64 LocalAdded = 0;

		for (int32 i = 0; i < Serialized.ShaderEntries.Num(); ++i)
		{
			const FShaderCodeEntry& Entry = Serialized.ShaderEntries[i];
			const uint32 UncompressedSize = Entry.GetUncompressedSize();
			if (UncompressedSize == 0)
			{
				continue;
			}

			// Skip RT shaders, not supported yet.
			if (IsRayTracingShaderFrequency(Entry.GetFrequency()))
			{
				continue;
			}

			Reader->Seek(HeaderEnd + static_cast<int64>(Entry.Offset));
			CompressedScratch.SetNumUninitialized(Entry.Size, EAllowShrinking::No);
			Reader->Serialize(CompressedScratch.GetData(), Entry.Size);
			if (Reader->IsError())
			{
				continue;
			}

			const uint8* BlobPtr = CompressedScratch.GetData();
			uint32 BlobSize = Entry.Size;
			if (Entry.IsCompressed())
			{
				Decompressed.SetNumUninitialized(UncompressedSize, EAllowShrinking::No);
				ShaderCodeArchive::DecompressShaderWithOodle(
					Decompressed.GetData(), UncompressedSize,
					CompressedScratch.GetData(), Entry.Size);
				BlobPtr = Decompressed.GetData();
				BlobSize = UncompressedSize;
			}

			const uint8* BytecodePtr = nullptr;
			uint32 BytecodeSize = 0;
			if (!SliceNativeBytecode(BlobPtr, static_cast<int32>(BlobSize), BytecodePtr, BytecodeSize))
			{
				continue;
			}

			FString PdbHashHex;
			if (!ExtractShaderDebugHash(BytecodePtr, BytecodeSize, PdbHashHex))
			{
				continue;
			}

			FIndexedShader Indexed;
			Indexed.ArchivePath = Path;
			Indexed.ShaderIndex = i;
			Indexed.ArchiveDataOffset = HeaderEnd + static_cast<int64>(Entry.Offset);
			Indexed.CompressedSize = Entry.Size;
			Indexed.UncompressedSize = UncompressedSize;
			Indexed.bCompressed = Entry.IsCompressed();
			Indexed.Frequency = Entry.GetFrequency();
			Indexed.PdbHashHex = PdbHashHex;
			InOutIndex.FindOrAdd(Indexed.PdbHashHex).Add(MoveTemp(Indexed));
			++LocalAdded;
		}

		OutShadersAdded += LocalAdded;
		return true;
	}

	bool BuildPdbIndex(const FString& ShaderCodeDir, FPdbIndex& OutIndex)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(ShaderCodeDir / TEXT("*.ushaderbytecode")), true, false);
		if (Files.Num() == 0)
		{
			UE_LOGF(LogNvdbgGenerator, Error, "No .ushaderbytecode files in '%ls'", *ShaderCodeDir);
			return false;
		}

		UE_LOGF(LogNvdbgGenerator, Display, "Indexing %d archive(s) in '%ls'", Files.Num(), *ShaderCodeDir);

		int64 TotalAdded = 0;
		int32 NumOk = 0;
		int32 NumFail = 0;
		for (const FString& Name : Files)
		{
			const FString Path = ShaderCodeDir / Name;
			if (IndexArchive(Path, OutIndex, TotalAdded))
			{
				++NumOk;
			}
			else
			{
				++NumFail;
			}
		}

		UE_LOGF(LogNvdbgGenerator, Display, "PDB index: %d archive(s) ok, %d failed; %lld shader entries indexed across %d unique PDB hashes",
			NumOk, NumFail, TotalAdded, OutIndex.Num());
		return NumFail == 0;
	}

	// ShaderArchive-<asset>-<format>-<platform>.ushaderbytecode -> <platform> (e.g. PCD3D_SM6).
	FString GetArchiveShaderPlatform(const FString& ArchivePath)
	{
		const FString Base = FPaths::GetBaseFilename(ArchivePath);
		FString Left, Platform;
		return Base.Split(TEXT("-"), &Left, &Platform, ESearchCase::IgnoreCase, ESearchDir::FromEnd) ? Platform : Base;
	}

	// A PS must pair with a same-platform VS: a cross-platform pair fails PSO creation
	// before the driver compiles either stage, so Aftermath never fires.
	void CollectGlobalVertexShadersByPlatform(const FPdbIndex& PdbIndex, TMap<FString, const FIndexedShader*>& OutByPlatform)
	{
		for (const TPair<FString, TArray<FIndexedShader>>& Pair : PdbIndex)
		{
			for (const FIndexedShader& Shader : Pair.Value)
			{
				if (Shader.Frequency == SF_Vertex &&
					Shader.ArchivePath.Contains(TEXT("ShaderArchive-Global-")))
				{
					const FString Platform = GetArchiveShaderPlatform(Shader.ArchivePath);
					if (!OutByPlatform.Contains(Platform))
					{
						OutByPlatform.Add(Platform, &Shader);
					}
				}
			}
		}
	}

	struct FAftermathState
	{
		FString OutputDir;
		FCriticalSection FileLock;
		TSet<FString> NvdbgFiles;
		int32 TotalCallbacks = 0;
	};
	static FAftermathState GAftermath;

	static void GFSDK_AFTERMATH_CALL OnAftermathShaderDebugInfo(
		const void* InShaderDebugInfo, const uint32 InShaderDebugInfoSize, void* /*UserData*/)
	{
		GFSDK_Aftermath_ShaderDebugInfoIdentifier Id = {};
		GFSDK_Aftermath_GetShaderDebugInfoIdentifier(
			GFSDK_Aftermath_Version_API, InShaderDebugInfo, InShaderDebugInfoSize, &Id);

		const FString FileName = FString::Printf(
			TEXT("%016llX-%016llX.nvdbg"),
			static_cast<unsigned long long>(Id.id[0]),
			static_cast<unsigned long long>(Id.id[1]));

		FScopeLock Lock(&GAftermath.FileLock);
		++GAftermath.TotalCallbacks;
		if (GAftermath.NvdbgFiles.Contains(FileName))
		{
			return;
		}
		const FString Path = GAftermath.OutputDir / FileName;
		TUniquePtr<FArchive> Writer{ IFileManager::Get().CreateFileWriter(*Path) };
		if (Writer)
		{
			Writer->Serialize(const_cast<void*>(InShaderDebugInfo), InShaderDebugInfoSize);
			Writer->Close();
		}
		if (!Writer || Writer->IsError())
		{
			UE_LOGF(LogNvdbgGenerator, Error, "Failed to write %ls", *Path);
			return;
		}
		GAftermath.NvdbgFiles.Add(FileName);
		UE_LOGF(LogNvdbgGenerator, Display, "Wrote %ls (%u bytes)", *FileName, InShaderDebugInfoSize);
	}

	static void GFSDK_AFTERMATH_CALL OnAftermathCrashDump(const void*, const uint32_t, void*) {}
	static void GFSDK_AFTERMATH_CALL OnAftermathDescription(PFN_GFSDK_Aftermath_AddGpuCrashDumpDescription, void*) {}

	struct FD3D12Context
	{
		TRefCountPtr<IDXGIFactory6>        Factory;
		TRefCountPtr<IDXGIAdapter1>        Adapter;
		TRefCountPtr<ID3D12Device>         Device;

		bool Init(const FString& OutputDir)
		{
			GAftermath.OutputDir = OutputDir;

			const FString AftermathDllDir = FPaths::EngineDir() /
				TEXT("Binaries/ThirdParty/NVIDIA/NVaftermath/Win64");
			const FString AftermathDllPath = AftermathDllDir / TEXT("GFSDK_Aftermath_Lib.x64.dll");
			void* AftermathDll = FPlatformProcess::GetDllHandle(*AftermathDllPath);
			if (!AftermathDll)
			{
				UE_LOGF(LogNvdbgGenerator, Error, "Failed to load Aftermath DLL at '%ls'", *AftermathDllPath);
				return false;
			}

			// Use DeferDebugInfoCallbacks=off so that the ShaderDebugInfoCb call fires synchronously
			// with CreateXxxPipelineState and we're able to collect nvdbg files.
			const auto EnRes = GFSDK_Aftermath_EnableGpuCrashDumps(
				GFSDK_Aftermath_Version_API,
				GFSDK_Aftermath_GpuCrashDumpWatchedApiFlags_DX,
				GFSDK_Aftermath_GpuCrashDumpFeatureFlags_Default,
				&OnAftermathCrashDump,
				&OnAftermathShaderDebugInfo,
				&OnAftermathDescription,
				nullptr,
				this);
			if (!GFSDK_Aftermath_SUCCEED(EnRes))
			{
				UE_LOGF(LogNvdbgGenerator, Error, "GFSDK_Aftermath_EnableGpuCrashDumps failed: 0x%x", static_cast<uint32>(EnRes));
				return false;
			}

			HRESULT Result = CreateDXGIFactory2(0, IID_PPV_ARGS(Factory.GetInitReference()));
			if (FAILED(Result))
			{
				UE_LOGF(LogNvdbgGenerator, Error, "CreateDXGIFactory2 failed: 0x%x", Result);
				return false;
			}

			constexpr UINT NvidiaVendorId = 0x10DE;
			UINT AdapterIndex = 0;
			TRefCountPtr<IDXGIAdapter1> Candidate;
			while (SUCCEEDED(Factory->EnumAdapterByGpuPreference(AdapterIndex++, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(Candidate.GetInitReference()))))
			{
				DXGI_ADAPTER_DESC1 Desc;
				Candidate->GetDesc1(&Desc);
				if ((Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0 && Desc.VendorId == NvidiaVendorId)
				{
					Adapter = Candidate;
					break;
				}
				Candidate.SafeRelease();
			}
			if (!Adapter.IsValid())
			{
				UE_LOGF(LogNvdbgGenerator, Error, "No NVIDIA adapter found (Aftermath requires NVIDIA)");
				return false;
			}

			DXGI_ADAPTER_DESC1 Desc{};
			Adapter->GetDesc1(&Desc);
			UE_LOGF(LogNvdbgGenerator, Display, "D3D12 adapter: %ls", Desc.Description);

			Result = D3D12CreateDevice(Adapter.GetReference(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(Device.GetInitReference()));
			if (FAILED(Result))
			{
				UE_LOGF(LogNvdbgGenerator, Error, "D3D12CreateDevice failed: 0x%x", Result);
				return false;
			}

			const uint32 AftermathFeatureFlags =
				GFSDK_Aftermath_FeatureFlags_Minimum |
				GFSDK_Aftermath_FeatureFlags_GenerateShaderDebugInfo;
			const auto InitRes = GFSDK_Aftermath_DX12_Initialize(
				GFSDK_Aftermath_Version_API, AftermathFeatureFlags, Device.GetReference());
			if (!GFSDK_Aftermath_SUCCEED(InitRes))
			{
				UE_LOGF(LogNvdbgGenerator, Error, "GFSDK_Aftermath_DX12_Initialize failed: 0x%x", static_cast<uint32>(InitRes));
				return false;
			}
			return true;
		}

		D3D12_RESOURCE_BINDING_TIER GetBindingTier() const
		{
			D3D12_FEATURE_DATA_D3D12_OPTIONS Options{};
			if (FAILED(Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof(Options))))
			{
				return D3D12_RESOURCE_BINDING_TIER_1;
			}
			return Options.ResourceBindingTier;
		}
	};

	void BuildComputePsoFromBlob(FD3D12Context& D3D, const TArray<uint8>& Blob, const FString& OutputDir, const FString& PdbHashHex)
	{
		WriteShaderBytecode(Blob, OutputDir, PdbHashHex);

		TRefCountPtr<ID3DBlob> RootSigBlob;
		int32 NativeOffset = 0;
		if (!BuildComputeShaderRootSignature(TConstArrayView<uint8>(Blob), D3D.GetBindingTier(), RootSigBlob, NativeOffset))
		{
			UE_LOGF(LogNvdbgGenerator, Error, "BuildComputeShaderRootSignature failed");
			return;
		}

		TRefCountPtr<ID3D12RootSignature> RootSignature;
		HRESULT Result = D3D.Device->CreateRootSignature(0, RootSigBlob->GetBufferPointer(), RootSigBlob->GetBufferSize(), IID_PPV_ARGS(RootSignature.GetInitReference()));
		if (FAILED(Result))
		{
			UE_LOGF(LogNvdbgGenerator, Error, "CreateRootSignature failed: 0x%x", Result);
			return;
		}

		const uint8* CsPtr = nullptr;
		uint32 CsSize = 0;
		if (!SliceNativeBytecode(Blob, CsPtr, CsSize))
		{
			return;
		}

		D3D12_COMPUTE_PIPELINE_STATE_DESC PsoDesc{};
		PsoDesc.pRootSignature = RootSignature.GetReference();
		PsoDesc.CS.pShaderBytecode = CsPtr;
		PsoDesc.CS.BytecodeLength = CsSize;

		TRefCountPtr<ID3D12PipelineState> Pso;
		Result = D3D.Device->CreateComputePipelineState(&PsoDesc, IID_PPV_ARGS(Pso.GetInitReference()));
		if (FAILED(Result))
		{
			UE_LOGF(LogNvdbgGenerator, Verbose, "CreateComputePipelineState failed: 0x%x (Aftermath may still have fired)", Result);
		}
	}

	void BuildGraphicsPso(
		FD3D12Context& D3D,
		const TArray<uint8>& VsBlob, const FString& VsPdbHash,
		const TArray<uint8>* PsBlob, const FString& PsPdbHash,
		const FString& OutputDir)
	{
		WriteShaderBytecode(VsBlob, OutputDir, VsPdbHash);
		if (PsBlob)
		{
			WriteShaderBytecode(*PsBlob, OutputDir, PsPdbHash);
		}

		TArray<uint8> Stages[SF_NumGraphicsFrequencies];
		Stages[SF_Vertex] = VsBlob;
		if (PsBlob)
		{
			Stages[SF_Pixel] = *PsBlob;
		}
		TRefCountPtr<ID3DBlob> RootSigBlob;
		if (!BuildGraphicsShaderRootSignature(Stages, D3D.GetBindingTier(), /*bHasInputLayout*/ true, RootSigBlob))
		{
			UE_LOGF(LogNvdbgGenerator, Error, "BuildGraphicsShaderRootSignature failed");
			return;
		}

		TRefCountPtr<ID3D12RootSignature> RootSignature;
		HRESULT Result = D3D.Device->CreateRootSignature(
			0, RootSigBlob->GetBufferPointer(), RootSigBlob->GetBufferSize(),
			IID_PPV_ARGS(RootSignature.GetInitReference()));
		if (FAILED(Result))
		{
			UE_LOGF(LogNvdbgGenerator, Error, "CreateRootSignature failed: 0x%x", Result);
			return;
		}

		const uint8* VsNativePtr = nullptr;
		uint32 VsNativeSize = 0;
		if (!SliceNativeBytecode(VsBlob, VsNativePtr, VsNativeSize))
		{
			return;
		}
		const uint8* PsNativePtr = nullptr;
		uint32 PsNativeSize = 0;
		if (PsBlob && !SliceNativeBytecode(*PsBlob, PsNativePtr, PsNativeSize))
		{
			return;
		}

		D3D12_GRAPHICS_PIPELINE_STATE_DESC PsoDesc{};
		PsoDesc.pRootSignature = RootSignature.GetReference();
		PsoDesc.VS.pShaderBytecode = VsNativePtr;
		PsoDesc.VS.BytecodeLength = VsNativeSize;
		if (PsBlob)
		{
			PsoDesc.PS.pShaderBytecode = PsNativePtr;
			PsoDesc.PS.BytecodeLength = PsNativeSize;
		}

		PsoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		PsoDesc.SampleDesc.Count = 1;
		PsoDesc.SampleMask = UINT_MAX;
		PsoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		PsoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		PsoDesc.RasterizerState.DepthClipEnable = 1;

		if (PsBlob)
		{
			PsoDesc.NumRenderTargets = 1;
			PsoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
			PsoDesc.DSVFormat = DXGI_FORMAT_UNKNOWN;
			PsoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
			for (uint32 i = 0; i < 8; ++i)
			{
				PsoDesc.BlendState.RenderTarget[i].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
			}
		}
		else
		{
			PsoDesc.NumRenderTargets = 0;
			PsoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
			PsoDesc.DepthStencilState.DepthEnable = 1;
			PsoDesc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
			PsoDesc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
		}

		TRefCountPtr<ID3D12PipelineState> Pso;
		Result = D3D.Device->CreateGraphicsPipelineState(&PsoDesc, IID_PPV_ARGS(Pso.GetInitReference()));
		if (FAILED(Result))
		{
			UE_LOGF(LogNvdbgGenerator, Verbose, "CreateGraphicsPipelineState failed: 0x%x (Aftermath may still have fired)", Result);
		}
	}

	void PrintHelp()
	{
		UE_LOGF(LogNvdbgGenerator, Display, "NvdbgGenerator - force-compile shaders to generate NVIDIA Aftermath .nvdbg files");
		UE_LOGF(LogNvdbgGenerator, Display, "");
		UE_LOGF(LogNvdbgGenerator, Display, "Required arguments:");
		UE_LOGF(LogNvdbgGenerator, Display, "-ShaderCodeDir=<dir>  Directory of .ushaderbytecode files");
		UE_LOGF(LogNvdbgGenerator, Display, "-Hashes=<hex>,<hex>   Comma-separated 32-hex shader PDB hashes");
		UE_LOGF(LogNvdbgGenerator, Display, "-OutputDir=<dir>      Directory where the resulting .nvdbg files and shader bytecode .bin files are written");
	}

	bool ParseOptions(FGeneratorOptions& Out)
	{
		FString HashesList;

		const TCHAR* CommandLine = FCommandLine::Get();
		FParse::Value(CommandLine, TEXT("-ShaderCodeDir="), Out.ShaderCodeDir);
		FParse::Value(CommandLine, TEXT("-OutputDir="), Out.OutputDir);
		FParse::Value(CommandLine, TEXT("-Hashes="), HashesList, false);

		if (Out.ShaderCodeDir.IsEmpty() || Out.OutputDir.IsEmpty() || HashesList.IsEmpty())
		{
			PrintHelp();
			return false;
		}

		FPaths::NormalizeDirectoryName(Out.ShaderCodeDir);
		FPaths::NormalizeDirectoryName(Out.OutputDir);

		HashesList.ParseIntoArray(Out.ShaderHashes, TEXT(","), true);
		for (FString& Token : Out.ShaderHashes)
		{
			Token.TrimStartAndEndInline();
			Token.ToUpperInline();
		}
		return true;
	}

} // namespace

int32 RunGenerator()
{
	FGeneratorOptions Options;
	if (!ParseOptions(Options))
	{
		return 1;
	}

	IFileManager::Get().MakeDirectory(*Options.OutputDir, true);

	FPdbIndex Index;
	if (!BuildPdbIndex(Options.ShaderCodeDir, Index))
	{
		return 1;
	}

	TMap<FString, const FIndexedShader*> GlobalVsByPlatform;
	CollectGlobalVertexShadersByPlatform(Index, GlobalVsByPlatform);

	FD3D12Context D3D;
	if (!D3D.Init(Options.OutputDir))
	{
		return 1;
	}

	int32 NumSkipped = 0;
	UE_LOGF(LogNvdbgGenerator, Display, "Num target PDB hashes: %d", Options.ShaderHashes.Num());
	for (const FString& Hash : Options.ShaderHashes)
	{
		const TArray<FIndexedShader>* Matches = Index.Find(Hash);
		if (!Matches || Matches->Num() == 0)
		{
			UE_LOGF(LogNvdbgGenerator, Warning, "Shader hash %ls unresolved (not present in any shader bytecode archive)", *Hash);
			++NumSkipped;
			continue;
		}
		const FIndexedShader& MatchedShader = (*Matches)[0];
		UE_LOGF(LogNvdbgGenerator, Display, "Building PSO for shader hash %ls (freq=%d, %ls / shader %d)",
			*Hash, static_cast<int32>(MatchedShader.Frequency),
			*FPaths::GetBaseFilename(MatchedShader.ArchivePath), MatchedShader.ShaderIndex);

		TArray<uint8> Blob;
		if (!LoadBytecode(MatchedShader, Blob))
		{
			UE_LOGF(LogNvdbgGenerator, Error, "Failed to load shader bytecode for hash %ls", *Hash);
			++NumSkipped;
			continue;
		}

		if (MatchedShader.Frequency == SF_Compute)
		{
			BuildComputePsoFromBlob(D3D, Blob, Options.OutputDir, MatchedShader.PdbHashHex);
		}
		else if (MatchedShader.Frequency == SF_Vertex)
		{
			BuildGraphicsPso(D3D, Blob, MatchedShader.PdbHashHex, nullptr, FString(), Options.OutputDir);
		}
		else if (MatchedShader.Frequency == SF_Pixel)
		{
			const FString Platform = GetArchiveShaderPlatform(MatchedShader.ArchivePath);
			const FIndexedShader* const* Found = GlobalVsByPlatform.Find(Platform);
			const FIndexedShader* VsPeer = Found ? *Found : nullptr;
			if (!VsPeer)
			{
				UE_LOGF(LogNvdbgGenerator, Warning, "No VS peer found for PS (platform %ls); skipping", *Platform);
				++NumSkipped;
				continue;
			}
			UE_LOGF(LogNvdbgGenerator, Display, "Paired with %ls", *VsPeer->PdbHashHex);
			TArray<uint8> VsBlob;
			if (!LoadBytecode(*VsPeer, VsBlob))
			{
				UE_LOGF(LogNvdbgGenerator, Error, "Failed to load peer bytecode");
				++NumSkipped;
				continue;
			}
			BuildGraphicsPso(D3D, VsBlob, VsPeer->PdbHashHex, &Blob, MatchedShader.PdbHashHex, Options.OutputDir);
		}
		else
		{
			UE_LOGF(LogNvdbgGenerator, Warning, "Unsupported frequency %d; skipping", static_cast<int32>(MatchedShader.Frequency));
			++NumSkipped;
		}
	}

	int32 NumNvdbg = 0;
	int32 NumCallbacks = 0;
	{
		FScopeLock Lock(&GAftermath.FileLock);
		NumNvdbg = GAftermath.NvdbgFiles.Num();
		NumCallbacks = GAftermath.TotalCallbacks;
	}

	UE_LOGF(LogNvdbgGenerator, Display,
		"Processed %d target hash(es), %d skipped; %d unique .nvdbg file(s) (%d Aftermath callback(s)) written to '%ls'",
		Options.ShaderHashes.Num(), NumSkipped, NumNvdbg, NumCallbacks, *Options.OutputDir);

	int32 RetCode = NumNvdbg > 0 ? 0 : 2;
	return RetCode;
}

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
	FTaskTagScope Scope(ETaskTag::EGameThread);

	GEngineLoop.PreInit(ArgC, ArgV);

	const double StartTime = FPlatformTime::Seconds();
	const int32 RetCode = RunGenerator();
	UE_LOGF(LogNvdbgGenerator, Display, "Total time: %.1f seconds", FPlatformTime::Seconds() - StartTime);

	RequestEngineExit(TEXT("Exiting"));
	FEngineLoop::AppPreExit();
	FModuleManager::Get().UnloadModulesAtShutdown();
	FEngineLoop::AppExit();
	return RetCode;
}
