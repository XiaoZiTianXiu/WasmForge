// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// GPU buffer readback to the log (WebGPUDebugDump.h).

#include "WebGPUDebugDump.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeLock.h"
#include "Math/Float16.h"

using namespace UE::WebGPU;

namespace
{
	constexpr uint64 MaxDumpBytes = 64 * 1024;
	constexpr int32 MaxBuffersPerDump = 4;

	struct FDumpRequest
	{
		FString NamePart;
		uint32 Frame = 0;   // the render frame at or after which it runs
		uint64 Offset = 0;
		uint64 Bytes = 4096;
		float Scan = 0.0f;   // > 0: log only the rows with a value at least this large (or not finite)
		uint32 Stride = 0, RowMask = 0;   // scan only rows (Offset within each Stride bytes) / 16 whose bit is set
	};

	struct FTracked
	{
		FString Name;
		uint64 Size = 0;
	};

	struct FInFlight
	{
		WGPUBuffer Staging = nullptr;
		FString Name;
		WGPUBuffer Source = nullptr;
		uint64 Offset = 0, Bytes = 0;
		uint32 Frame = 0;
		float Scan = 0.0f;
		uint32 Stride = 0, RowMask = 0;
	};

	struct FTextureRequest
	{
		FString NamePart;
		uint32 Frame = 0;
		int32 X = 0, Y = 0, W = 0, H = 0;   // 0 width: the whole texture
		int32 Step = 1;
	};

	struct FTrackedTexture
	{
		FString Name;
		EPixelFormat Format = PF_Unknown;
		WGPUTextureFormat Created = WGPUTextureFormat_Undefined;   // what the texture was made as (PF_A8 is RGBA8, say)
		uint32 Width = 0, Height = 0, Samples = 1;
	};

	/** The texel size of a created format the dump can copy and decode, else 0 */
	uint32 TexelBytes(WGPUTextureFormat Format)
	{
		switch (Format)
		{
		case WGPUTextureFormat_R8Unorm: return 1;
		case WGPUTextureFormat_RG8Unorm: case WGPUTextureFormat_R16Float: return 2;
		case WGPUTextureFormat_RGBA8Unorm: case WGPUTextureFormat_RGBA8UnormSrgb: case WGPUTextureFormat_BGRA8Unorm: case WGPUTextureFormat_BGRA8UnormSrgb:
		case WGPUTextureFormat_RG16Float: case WGPUTextureFormat_R32Float: case WGPUTextureFormat_R32Uint: return 4;
		case WGPUTextureFormat_RGBA16Float: case WGPUTextureFormat_RG32Float: return 8;
		case WGPUTextureFormat_RGBA32Float: return 16;
		default: return 0;
		}
	}

	/** Channels and kind of a created format, for decoding */
	void TexelLayout(WGPUTextureFormat Format, int32& Channels, int32& ChannelBytes, bool& bFloat)
	{
		bFloat = false;
		switch (Format)
		{
		case WGPUTextureFormat_R8Unorm: Channels = 1; ChannelBytes = 1; break;
		case WGPUTextureFormat_RG8Unorm: Channels = 2; ChannelBytes = 1; break;
		case WGPUTextureFormat_RGBA8Unorm: case WGPUTextureFormat_RGBA8UnormSrgb: case WGPUTextureFormat_BGRA8Unorm: case WGPUTextureFormat_BGRA8UnormSrgb: Channels = 4; ChannelBytes = 1; break;
		case WGPUTextureFormat_R16Float: Channels = 1; ChannelBytes = 2; bFloat = true; break;
		case WGPUTextureFormat_RG16Float: Channels = 2; ChannelBytes = 2; bFloat = true; break;
		case WGPUTextureFormat_RGBA16Float: Channels = 4; ChannelBytes = 2; bFloat = true; break;
		case WGPUTextureFormat_R32Float: Channels = 1; ChannelBytes = 4; bFloat = true; break;
		case WGPUTextureFormat_R32Uint: Channels = 1; ChannelBytes = 4; break;
		case WGPUTextureFormat_RG32Float: Channels = 2; ChannelBytes = 4; bFloat = true; break;
		case WGPUTextureFormat_RGBA32Float: Channels = 4; ChannelBytes = 4; bFloat = true; break;
		default: Channels = 1; ChannelBytes = 4; break;
		}
	}

	struct FTextureInFlight
	{
		WGPUBuffer Staging = nullptr;
		FTrackedTexture Texture;
		WGPUTexture Source = nullptr;
		uint32 X = 0, Y = 0, W = 0, H = 0, BytesPerRow = 0, Step = 1;
		uint32 Frame = 0;
	};

	constexpr uint64 MaxTextureCopyBytes = 16 * 1024 * 1024;
	constexpr int32 MaxTextureLines = 4096;

	TArray<FTextureRequest> GTextureRequests;   // any thread adds (GRequestsLock); the executor takes
	TMap<WGPUTexture, FTrackedTexture> GTrackedTextures;   // executor
	TArray<FTextureInFlight> GTexturesRecorded;   // executor

	FCriticalSection GRequestsLock;
	TArray<FDumpRequest> GRequests;   // any thread adds; the executor takes
	TMap<WGPUBuffer, FTracked> GTracked;   // executor
	TArray<FInFlight> GRecorded;   // executor: copied in the submission being recorded

	void AddRequest(FDumpRequest&& Request)
	{
		FScopeLock Lock(&GRequestsLock);
		GRequests.Add(MoveTemp(Request));
	}

	FAutoConsoleCommand GDumpCommand(TEXT("r.WebGPU.DumpBuffer"),
		TEXT("r.WebGPU.DumpBuffer <name part> [offset] [bytes]: logs the GPU contents of every live buffer whose name contains the part (needs -WebGPUDumpBuffers)"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() == 0)
			{
				return;
			}
			FDumpRequest Request;
			Request.NamePart = Args[0];
			Request.Frame = 0;
			if (Args.Num() > 1) { Request.Offset = FCString::Strtoui64(*Args[1], nullptr, 0); }
			if (Args.Num() > 2) { Request.Bytes = FCString::Strtoui64(*Args[2], nullptr, 0); }
			if (Args.Num() > 3) { Request.Scan = FCString::Atof(*Args[3]); }
			AddRequest(MoveTemp(Request));
		}));

	FAutoConsoleCommand GDumpTextureCommand(TEXT("r.WebGPU.DumpTexture"),
		TEXT("r.WebGPU.DumpTexture <name part> [x y w h [step]]: logs mip 0 of every live texture whose name contains the part (needs -WebGPUDumpBuffers)"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() == 0)
			{
				return;
			}
			FTextureRequest Request;
			Request.NamePart = Args[0];
			if (Args.Num() >= 5)
			{
				Request.X = FCString::Atoi(*Args[1]); Request.Y = FCString::Atoi(*Args[2]);
				Request.W = FCString::Atoi(*Args[3]); Request.H = FCString::Atoi(*Args[4]);
			}
			if (Args.Num() >= 6) { Request.Step = FMath::Max(1, FCString::Atoi(*Args[5])); }
			FScopeLock Lock(&GRequestsLock);
			GTextureRequests.Add(MoveTemp(Request));
		}));

	void ArmTexturesFromCommandLine()
	{
		FString Spec;
		if (!FParse::Value(FCommandLine::Get(), TEXT("WebGPUDumpTexture="), Spec, false))
		{
			return;
		}
		TArray<FString> Parts;
		Spec.ParseIntoArray(Parts, TEXT(":"));
		if (Parts.Num() == 0)
		{
			return;
		}
		FTextureRequest Request;
		Request.NamePart = Parts[0];
		if (Parts.Num() > 1) { Request.Frame = uint32(FCString::Atoi(*Parts[1])); }
		if (Parts.Num() > 5)
		{
			Request.X = FCString::Atoi(*Parts[2]); Request.Y = FCString::Atoi(*Parts[3]);
			Request.W = FCString::Atoi(*Parts[4]); Request.H = FCString::Atoi(*Parts[5]);
		}
		if (Parts.Num() > 6) { Request.Step = FMath::Max(1, FCString::Atoi(*Parts[6])); }
		FScopeLock Lock(&GRequestsLock);
		GTextureRequests.Add(MoveTemp(Request));
	}

	/** One texel's channels as text (by the created format), the raw bytes in hex */
	FString DecodeTexel(WGPUTextureFormat Format, const uint8* Texel, uint32 Bytes)
	{
		FString Out;
		int32 Channels = 1, ChannelBytes = 4;
		bool bFloat = false;
		TexelLayout(Format, Channels, ChannelBytes, bFloat);
		for (int32 Channel = 0; Channel < Channels; ++Channel)
		{
			const uint8* At = Texel + Channel * ChannelBytes;
			if (ChannelBytes == 4 && bFloat) { float F; FMemory::Memcpy(&F, At, 4); Out += FString::Printf(TEXT("%g "), F); }
			else if (ChannelBytes == 4) { uint32 U; FMemory::Memcpy(&U, At, 4); Out += FString::Printf(TEXT("%u "), U); }
			else if (ChannelBytes == 2) { FFloat16 H; FMemory::Memcpy(&H.Encoded, At, 2); Out += FString::Printf(TEXT("%g "), float(H)); }
			else { Out += FString::Printf(TEXT("%.3f "), At[0] / 255.0f); }
		}
		Out += TEXT("[");
		for (uint32 Byte = 0; Byte < Bytes; ++Byte) { Out += FString::Printf(TEXT("%02x"), Texel[Byte]); }
		Out += TEXT("]");
		return Out;
	}

	void LogTextureDump(const FTextureInFlight& Dump, const uint8* Data)
	{
		const uint32 Bpp = TexelBytes(Dump.Texture.Created);
		UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMPTEX %ls %p frame=%u %ls %ux%u region %u,%u %ux%u step %u", *Dump.Texture.Name, Dump.Source, Dump.Frame,
			GPixelFormats[Dump.Texture.Format].Name, Dump.Texture.Width, Dump.Texture.Height, Dump.X, Dump.Y, Dump.W, Dump.H, Dump.Step);
		int32 Lines = 0;
		for (uint32 Row = 0; Row < Dump.H && Lines < MaxTextureLines; Row += Dump.Step)
		{
			FString Line;
			int32 Count = 0;
			for (uint32 Col = 0; Col < Dump.W; Col += Dump.Step)
			{
				Line += DecodeTexel(Dump.Texture.Created, Data + uint64(Row) * Dump.BytesPerRow + uint64(Col) * Bpp, Bpp) + TEXT(" | ");
				if (++Count == 16 || Col + Dump.Step >= Dump.W)
				{
					UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMPTEX %ls y=%u x=%u: %ls", *Dump.Texture.Name, Dump.Y + Row, Dump.X + Col - (Count - 1) * Dump.Step, *Line);
					Line.Reset();
					Count = 0;
					if (++Lines >= MaxTextureLines) { break; }
				}
			}
		}
	}

	void ArmFromCommandLine()
	{
		static bool bDone = false;
		if (bDone)
		{
			return;
		}
		bDone = true;
		ArmTexturesFromCommandLine();
		FString Specs;
		if (!FParse::Value(FCommandLine::Get(), TEXT("WebGPUDumpBuffer="), Specs, false))
		{
			return;
		}
		TArray<FString> Each;
		Specs.ParseIntoArray(Each, TEXT(";"));
		for (const FString& Spec : Each)
		{
			TArray<FString> Parts;
			Spec.ParseIntoArray(Parts, TEXT(":"));
			if (Parts.Num() == 0)
			{
				continue;
			}
			FDumpRequest Request;
			Request.NamePart = Parts[0];
			if (Parts.Num() > 1) { Request.Frame = uint32(FCString::Atoi(*Parts[1])); }
			if (Parts.Num() > 2) { Request.Offset = FCString::Strtoui64(*Parts[2], nullptr, 0); }
			if (Parts.Num() > 3) { Request.Bytes = FCString::Strtoui64(*Parts[3], nullptr, 0); }
			if (Parts.Num() > 4) { Request.Scan = FCString::Atof(*Parts[4]); }
			if (Parts.Num() > 5) { Request.Stride = uint32(FCString::Atoi(*Parts[5])); }
			if (Parts.Num() > 6) { Request.RowMask = uint32(FCString::Strtoui64(*Parts[6], nullptr, 0)); }
			AddRequest(MoveTemp(Request));
		}
	}

	void LogScan(const FInFlight& Dump, const uint8* Data)
	{
		uint64 Rows = 0, Over = 0, NotFinite = 0;
		float Largest = 0.0f;
		uint64 LargestAt = 0;
		int32 Logged = 0;
		for (uint64 Row = 0; Row + 16 <= Dump.Bytes; Row += 16, ++Rows)
		{
			const uint64 RowInStride = Dump.Stride >= 16 ? ((Dump.Offset + Row) % Dump.Stride) / 16 : 0;
			if (Dump.Stride >= 16 && Dump.RowMask && (RowInStride >= 32 || !(Dump.RowMask & (1u << RowInStride))))
			{
				continue;   // a row the mask leaves out
			}
			float F[4];
			FMemory::Memcpy(F, Data + Row, 16);
			bool bHit = false, bBad = false;
			for (const float V : F)
			{
				if (!FMath::IsFinite(V)) { bBad = true; }
				else if (FMath::Abs(V) >= Dump.Scan) { bHit = true; }
				if (FMath::IsFinite(V) && FMath::Abs(V) > Largest) { Largest = FMath::Abs(V); LargestAt = Dump.Offset + Row; }
			}
			Over += bHit ? 1 : 0;
			NotFinite += bBad ? 1 : 0;
			if ((bHit || bBad) && Logged < 2000)
			{
				++Logged;
				uint32 W[4];
				FMemory::Memcpy(W, Data + Row, 16);
				UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMP %ls +%llu: %g %g %g %g | %08x %08x %08x %08x", *Dump.Name, (unsigned long long)(Dump.Offset + Row),
					F[0], F[1], F[2], F[3], W[0], W[1], W[2], W[3]);
			}
		}
		UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMP_SCAN %ls %p frame=%u from +%llu bytes %llu: %llu rows, %llu with |v| >= %g, %llu not finite, largest %g at +%llu",
			*Dump.Name, Dump.Source, Dump.Frame, (unsigned long long)Dump.Offset, (unsigned long long)Dump.Bytes, (unsigned long long)Rows,
			(unsigned long long)Over, Dump.Scan, (unsigned long long)NotFinite, Largest, (unsigned long long)LargestAt);
	}

	void LogDump(const FInFlight& Dump, const uint8* Data)
	{
		if (Dump.Scan > 0.0f)
		{
			LogScan(Dump, Data);
			return;
		}
		UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMP %ls %p frame=%u bytes %llu from +%llu", *Dump.Name, Dump.Source, Dump.Frame,
			(unsigned long long)Dump.Bytes, (unsigned long long)Dump.Offset);
		for (uint64 Row = 0; Row < Dump.Bytes; Row += 16)
		{
			uint32 W[4] = {};
			FMemory::Memcpy(W, Data + Row, size_t(FMath::Min<uint64>(16, Dump.Bytes - Row)));   // a short last row is zero-filled
			float F[4];
			FMemory::Memcpy(F, W, 16);
			UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMP %ls +%llu: %g %g %g %g | %08x %08x %08x %08x", *Dump.Name, (unsigned long long)(Dump.Offset + Row),
				F[0], F[1], F[2], F[3], W[0], W[1], W[2], W[3]);
		}
	}
}

bool UE::WebGPU::BufferDumpsEnabled()
{
	static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("WebGPUDumpBuffers")) || FCString::Strifind(FCommandLine::Get(), TEXT("WebGPUDumpBuffer="))
		|| FCString::Strifind(FCommandLine::Get(), TEXT("WebGPUDumpTexture="));
	return bEnabled;
}

void UE::WebGPU::TrackBuffer(WGPUBuffer Buffer, const FAnsiString& Name, uint64 Size)
{
	if (BufferDumpsEnabled() && Buffer)
	{
		GTracked.Add(Buffer, FTracked{ FString(Name), Size });
	}
}

FString UE::WebGPU::TrackedBufferName(WGPUBuffer Buffer)
{
	const FTracked* Found = BufferDumpsEnabled() && Buffer ? GTracked.Find(Buffer) : nullptr;
	return Found ? Found->Name : FString();
}

void UE::WebGPU::UntrackBuffer(WGPUBuffer Buffer)
{
	if (BufferDumpsEnabled())
	{
		GTracked.Remove(Buffer);
	}
}

void UE::WebGPU::TrackTexture(WGPUTexture Texture, const FString& Name, EPixelFormat Format, WGPUTextureFormat Created, uint32 Width, uint32 Height, uint32 Samples)
{
	if (BufferDumpsEnabled() && Texture)
	{
		GTrackedTextures.Add(Texture, FTrackedTexture{ Name, Format, Created, Width, Height, Samples });
	}
}

void UE::WebGPU::UntrackTexture(WGPUTexture Texture)
{
	if (BufferDumpsEnabled())
	{
		GTrackedTextures.Remove(Texture);
	}
}

namespace
{
	void RecordTextureDumps(WGPUCommandEncoder Encoder)
	{
		TArray<FTextureRequest> Ready;
		{
			FScopeLock Lock(&GRequestsLock);
			const uint32 Frame = GFrameNumberRenderThread;
			for (int32 Index = GTextureRequests.Num() - 1; Index >= 0; --Index)
			{
				if (GTextureRequests[Index].Frame <= Frame)
				{
					Ready.Add(MoveTemp(GTextureRequests[Index]));
					GTextureRequests.RemoveAt(Index);
				}
			}
		}
		for (const FTextureRequest& Request : Ready)
		{
			int32 Found = 0;
			for (const TPair<WGPUTexture, FTrackedTexture>& Pair : GTrackedTextures)
			{
				const FTrackedTexture& T = Pair.Value;
				const FPixelFormatInfo& Info = GPixelFormats[T.Format];
				if (!T.Name.Contains(Request.NamePart))
				{
					continue;
				}
				if (TexelBytes(T.Created) == 0 || T.Samples > 1)
				{
					UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMPTEX %ls: format %ls (WebGPU %d, %u samples) not dumped", *T.Name, Info.Name, int32(T.Created), T.Samples);
					continue;
				}
				if (Found++ == MaxBuffersPerDump)
				{
					break;
				}
				FTextureInFlight Dump;
				Dump.Texture = T;
				Dump.Source = Pair.Key;
				Dump.Frame = GFrameNumberRenderThread;
				Dump.X = uint32(FMath::Clamp(Request.X, 0, int32(T.Width) - 1));
				Dump.Y = uint32(FMath::Clamp(Request.Y, 0, int32(T.Height) - 1));
				Dump.W = Request.W > 0 ? FMath::Min<uint32>(uint32(Request.W), T.Width - Dump.X) : T.Width - Dump.X;
				Dump.H = Request.H > 0 ? FMath::Min<uint32>(uint32(Request.H), T.Height - Dump.Y) : T.Height - Dump.Y;
				Dump.Step = uint32(FMath::Max(1, Request.Step));
				Dump.BytesPerRow = Align(Dump.W * TexelBytes(T.Created), 256u);
				while (uint64(Dump.BytesPerRow) * Dump.H > MaxTextureCopyBytes && Dump.H > 1)
				{
					Dump.H /= 2;   // the region's first rows only
				}
				WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
				Desc.size = uint64(Dump.BytesPerRow) * Dump.H;
				Desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
				Dump.Staging = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
				WGPUTexelCopyTextureInfo Source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
				Source.texture = Pair.Key;
				Source.origin = { Dump.X, Dump.Y, 0 };
				WGPUTexelCopyBufferInfo Destination = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
				Destination.buffer = Dump.Staging;
				Destination.layout.bytesPerRow = Dump.BytesPerRow;
				Destination.layout.rowsPerImage = Dump.H;
				const WGPUExtent3D Extent = { Dump.W, Dump.H, 1 };
				wgpuCommandEncoderCopyTextureToBuffer(Encoder, &Source, &Destination, &Extent);
				GTexturesRecorded.Add(MoveTemp(Dump));
			}
			if (Found == 0)
			{
				UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMPTEX no live texture named *%ls* (%d tracked)", *Request.NamePart, GTrackedTextures.Num());
			}
		}
	}

	void StartTextureDumps()
	{
		for (FTextureInFlight& Dump : GTexturesRecorded)
		{
			GWebGPUExecutor.BeginAsync();
			FTextureInFlight* Held = new FTextureInFlight(Dump);
			WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
			Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
			Callback.userdata1 = Held;
			Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView, void* User1, void*)
			{
				FTextureInFlight* Dump = static_cast<FTextureInFlight*>(User1);
				const size_t Size = size_t(uint64(Dump->BytesPerRow) * Dump->H);
				if (Status == WGPUMapAsyncStatus_Success)
				{
					if (const uint8* Data = static_cast<const uint8*>(wgpuBufferGetConstMappedRange(Dump->Staging, 0, Size)))
					{
						LogTextureDump(*Dump, Data);
					}
					wgpuBufferUnmap(Dump->Staging);
				}
				wgpuBufferRelease(Dump->Staging);
				delete Dump;
				GWebGPUExecutor.EndAsync();
			};
			wgpuBufferMapAsync(Dump.Staging, WGPUMapMode_Read, 0, size_t(uint64(Dump.BytesPerRow) * Dump.H), Callback);
		}
		GTexturesRecorded.Reset();
	}
}

namespace
{
	struct FWindowRequest { WGPUBuffer Source; FString Label; uint64 Offset; uint64 Bytes; };
	TArray<FWindowRequest> GWindowRequests;   // executor: copied as the pass ends
	TArray<FWindowRequest> GWindowRequestsEnd;   // executor: the same windows copied at the end of the submission
	uint32 GWindowFrame = 0;
	int32 GWindowsThisFrame = 0;
}

void UE::WebGPU::DumpBufferWindow(WGPUBuffer Source, const FString& Label, uint64 Offset, uint64 Bytes)
{
	if (GWindowFrame != GFrameNumberRenderThread)
	{
		GWindowFrame = GFrameNumberRenderThread;
		GWindowsThisFrame = 0;
	}
	if (Source && Bytes >= 16 && GWindowsThisFrame++ < 1024)
	{
		wgpuBufferAddRef(Source);   // twice: the pass-end and the submit-end copy each release one once recorded
		wgpuBufferAddRef(Source);
		GWindowRequests.Add({ Source, Label + TEXT("@passend"), Offset & ~uint64(3), FMath::Min<uint64>(Align(Bytes, uint64(16)), MaxDumpBytes) });
		GWindowRequestsEnd.Add({ Source, Label + TEXT("@submitend"), Offset & ~uint64(3), FMath::Min<uint64>(Align(Bytes, uint64(16)), MaxDumpBytes) });
	}
}

void UE::WebGPU::RecordWindowDumps(WGPUCommandEncoder Encoder)
{
	if (Encoder && GWindowRequests.Num())
	{
		for (const FWindowRequest& Window : GWindowRequests)
		{
			WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
			Desc.size = Window.Bytes;
			Desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
			FInFlight Dump;
			Dump.Staging = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
			Dump.Name = Window.Label;
			Dump.Source = Window.Source;
			Dump.Offset = Window.Offset;
			Dump.Bytes = Window.Bytes;
			Dump.Frame = GFrameNumberRenderThread;
			wgpuCommandEncoderCopyBufferToBuffer(Encoder, Window.Source, Window.Offset, Dump.Staging, 0, Window.Bytes);
			wgpuBufferRelease(Window.Source);   // the encoder holds it now
			GRecorded.Add(MoveTemp(Dump));
		}
		GWindowRequests.Reset();
	}
}

void UE::WebGPU::RecordBufferDumps(WGPUCommandEncoder Encoder)
{
	RecordWindowDumps(Encoder);
	if (Encoder && GWindowRequestsEnd.Num())
	{
		Swap(GWindowRequests, GWindowRequestsEnd);
		RecordWindowDumps(Encoder);
		GWindowRequestsEnd.Reset();
	}
	if (!BufferDumpsEnabled() || !Encoder)
	{
		return;
	}
	ArmFromCommandLine();
	RecordTextureDumps(Encoder);
	TArray<FDumpRequest> Ready;
	{
		FScopeLock Lock(&GRequestsLock);
		const uint32 Frame = GFrameNumberRenderThread;
		for (int32 Index = GRequests.Num() - 1; Index >= 0; --Index)
		{
			if (GRequests[Index].Frame <= Frame)
			{
				Ready.Add(MoveTemp(GRequests[Index]));
				GRequests.RemoveAt(Index);
			}
		}
	}
	for (const FDumpRequest& Request : Ready)
	{
		int32 Found = 0;
		for (const TPair<WGPUBuffer, FTracked>& Pair : GTracked)
		{
			if (!Pair.Value.Name.Contains(Request.NamePart) || Request.Offset >= Pair.Value.Size)
			{
				continue;
			}
			if (Found++ == MaxBuffersPerDump)
			{
				break;
			}
			const uint64 Offset = Request.Offset & ~uint64(3);
			const uint64 Cap = Request.Scan > 0.0f ? 64ull * 1024 * 1024 : MaxDumpBytes;
			const uint64 Bytes = FMath::Min<uint64>(Align(FMath::Min(Request.Bytes, Cap), uint64(16)), (Pair.Value.Size - Offset) & ~uint64(3));
			if (Bytes == 0)
			{
				continue;
			}
			WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
			Desc.size = Align(Bytes, uint64(16));
			Desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
			FInFlight Dump;
			Dump.Staging = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
			Dump.Name = Pair.Value.Name;
			Dump.Source = Pair.Key;
			Dump.Offset = Offset;
			Dump.Bytes = Bytes;
			Dump.Frame = GFrameNumberRenderThread;
			Dump.Scan = Request.Scan;
			Dump.Stride = Request.Stride;
			Dump.RowMask = Request.RowMask;
			// Needs the source's CopySrc usage (BufferUsage in WebGPUResources.cpp gives it to every buffer)
			wgpuCommandEncoderCopyBufferToBuffer(Encoder, Pair.Key, Offset, Dump.Staging, 0, Bytes);
			GRecorded.Add(MoveTemp(Dump));
		}
		if (Found == 0)
		{
			UE_LOGF(LogWebGPU, Display, "WEBGPU_DUMP no live buffer named *%ls* (%d tracked)", *Request.NamePart, GTracked.Num());
		}
	}
}

void UE::WebGPU::StartBufferDumps()
{
	StartTextureDumps();
	if (GRecorded.Num() == 0)
	{
		return;
	}
	for (FInFlight& Dump : GRecorded)
	{
		GWebGPUExecutor.BeginAsync();
		FInFlight* Held = new FInFlight(Dump);
		WGPUBufferMapCallbackInfo Callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
		Callback.mode = WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
		Callback.userdata1 = Held;
		Callback.callback = [](WGPUMapAsyncStatus Status, WGPUStringView, void* User1, void*)
		{
			FInFlight* Dump = static_cast<FInFlight*>(User1);
			if (Status == WGPUMapAsyncStatus_Success)
			{
				if (const uint8* Data = static_cast<const uint8*>(wgpuBufferGetConstMappedRange(Dump->Staging, 0, size_t(Align(Dump->Bytes, uint64(16))))))
				{
					LogDump(*Dump, Data);
				}
				wgpuBufferUnmap(Dump->Staging);
			}
			wgpuBufferRelease(Dump->Staging);
			delete Dump;
			GWebGPUExecutor.EndAsync();
		};
		wgpuBufferMapAsync(Dump.Staging, WGPUMapMode_Read, 0, size_t(Align(Dump.Bytes, uint64(16))), Callback);
	}
	GRecorded.Reset();
}
