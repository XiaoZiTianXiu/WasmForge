// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Tests of the WebGPU RHI through UE's RHI command lists, each into a 256x256
// offscreen target read back with ReadSurfaceData. Prints one line per test and WEBGPUHELLO PASS or WEBGPUHELLO FAIL <test>.
// Natively: Dawn on D3D12. In the browser: emdawnwebgpu; with -present the T2 triangle also goes to the page's canvas.

#include "CoreMinimal.h"
#include "RequiredProgramMainCPPInclude.h"
#include "DynamicRHI.h"
#include "RHI.h"
#include "RHICommandList.h"
#include "RHIResourceUtils.h"
#include "RHIGPUReadback.h"
#include "Containers/DynamicRHIResourceArray.h"
#include "RHIStaticStates.h"
#include "PipelineStateCache.h"
#include "RenderResource.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Modules/ModuleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeLock.h"
#include "Misc/ScopeExit.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DataDrivenPlatformInfoRegistry.h"
#include "Async/Async.h"
#include "WebGPUShaderCode.h"
#include "WebGPURHI.h"
#include "WebGPUPrivate.h"   // T15 and the Dawn probe: the RHI's executor and device
#include "WebGPUPipelinePrewarm.h"   // T23: the prewarm entry point and its counts
#include "WebGPUQueries.h"   // T26: the GPU frame time the RHI publishes
#if PLATFORM_WASM
#include "WasmStartup.h"
#include <emscripten/proxying.h>
#include <emscripten/threading.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogWebGPUHello, Log, All);

IMPLEMENT_APPLICATION(WebGPUHello, "WebGPUHello");

namespace
{
	constexpr int32 TestSize = 256;
	int32 GFailures = 0;
	FString GFirstFailure;
	std::atomic<const TCHAR*> GCurrentTest { TEXT("startup") };   // the test running, named by the run watchdog

	/**
	 * -WebGPUHelloTimeout=<s>: the run watchdog's limit, 1 to 3600 s (default 180). A value of 0 or less, or one that is not
	 * a number, keeps the default and is warned about; a larger one is capped. The value used is logged at start-up
	 */
	uint64 RunWatchdogMillis()
	{
		constexpr int64 DefaultSeconds = 180, MaxSeconds = 3600;
		int64 Seconds = DefaultSeconds;
		FString Given;
		FString Note;
		if (FParse::Value(FCommandLine::Get(), TEXT("WebGPUHelloTimeout="), Given))
		{
			const int64 Asked = Given.IsNumeric() ? FCString::Atoi64(*Given) : 0;
			if (Asked <= 0)
			{
				Note = FString::Printf(TEXT(" (-WebGPUHelloTimeout=%s ignored: it must be 1 to %lld s)"), *Given, (long long)MaxSeconds);
			}
			else if (Asked > MaxSeconds)
			{
				Seconds = MaxSeconds;
				Note = FString::Printf(TEXT(" (-WebGPUHelloTimeout=%s capped at %lld s)"), *Given, (long long)MaxSeconds);
			}
			else
			{
				Seconds = Asked;
			}
		}
		const FString Line = FString::Printf(TEXT("WEBGPUHELLO run watchdog %lld s%s"), (long long)Seconds, *Note);
		FPlatformMisc::LocalPrint(*Line);
		if (Note.IsEmpty())
		{
			UE_LOGF(LogWebGPUHello, Display, "%ls", *Line);
		}
		else
		{
			UE_LOGF(LogWebGPUHello, Warning, "%ls", *Line);
		}
		return uint64(Seconds) * 1000u;
	}

	/**
	 * The run watchdog (with threads only: without them it cannot run beside the tests): when the tests have not finished
	 * within -WebGPUHelloTimeout, the test that is running is reported as failed ("timed out", through the log too) and the
	 * program exits with 1, so a hang reads as a named failure. On the web the exit is proxied to the browser main thread: if
	 * that thread is the one that hangs, the lines are printed and the harness's own timeout ends the run
	 */
	struct FRunWatchdog
	{
		FEvent* Done = nullptr;
		TFuture<void> Thread;
		void Start()
		{
			if (!FPlatformProcess::SupportsMultithreading())
			{
				// no watchdog without threads: say so, and do not report a limit that nothing applies
				FPlatformMisc::LocalPrint(TEXT("WEBGPUHELLO run watchdog off (no threads)"));
				UE_LOGF(LogWebGPUHello, Display, "WEBGPUHELLO run watchdog off (no threads)");
				return;
			}
			const uint64 Millis = RunWatchdogMillis();
			Done = FPlatformProcess::GetSynchEventFromPool(true);
			Thread = Async(EAsyncExecution::Thread, [this, Millis]()
			{
				if (!Done->Wait(uint32(Millis)))   // at most 3,600,000 ms: below MAX_uint32, which FEvent reads as no limit
				{
					const FString Line = FString::Printf(TEXT("WEBGPUHELLO test-fail %s timed out after %llu s"), GCurrentTest.load(), (unsigned long long)(Millis / 1000u));
					const FString Result = FString::Printf(TEXT("WEBGPUHELLO FAIL %s"), GCurrentTest.load());
					FPlatformMisc::LocalPrint(*Line);
					FPlatformMisc::LocalPrint(*Result);
					UE_LOGF(LogWebGPUHello, Error, "%ls", *Line);
					UE_LOGF(LogWebGPUHello, Error, "%ls", *Result);
					GLog->Flush();
					fflush(stdout);
#if PLATFORM_WASM
					FWasmStartup::ExitProcess(1);
#else
					FPlatformMisc::RequestExitWithStatus(true, 1, TEXT("WebGPUHello timed out"));
#endif
				}
			});
		}
		void Stop()
		{
			if (Done)
			{
				Done->Trigger();
				Thread.Wait();
				FPlatformProcess::ReturnSynchEventToPool(Done);
				Done = nullptr;
			}
		}
	};

	void Report(const TCHAR* Name, bool bPassed, const FString& Detail)
	{
		const FString Line = FString::Printf(TEXT("WEBGPUHELLO %s %s %s"), bPassed ? TEXT("test-pass") : TEXT("test-fail"), Name, *Detail);
		FPlatformMisc::LocalPrint(*Line);
		UE_LOGF(LogWebGPUHello, Display, "%ls", *Line);
		if (!bPassed && GFailures++ == 0)
		{
			GFirstFailure = Name;
		}
	}

	bool Near(FColor A, FColor B, int32 Tolerance = 3)
	{
		return FMath::Abs(int32(A.R) - B.R) <= Tolerance && FMath::Abs(int32(A.G) - B.G) <= Tolerance && FMath::Abs(int32(A.B) - B.B) <= Tolerance && FMath::Abs(int32(A.A) - B.A) <= Tolerance;
	}

	FString ColorText(FColor C) { return FString::Printf(TEXT("(%d,%d,%d,%d)"), C.R, C.G, C.B, C.A); }

	/** Writes a PPM next to the log (no image libraries in this program) */
	void SaveImage(const TCHAR* Name, const TArray<FColor>& Pixels, int32 Width, int32 Height)
	{
		TArray<uint8> Bytes;
		const FAnsiString Header = FAnsiString::Printf("P6\n%d %d\n255\n", Width, Height);
		Bytes.Append(reinterpret_cast<const uint8*>(*Header), Header.Len());
		for (const FColor& C : Pixels) { Bytes.Add(C.R); Bytes.Add(C.G); Bytes.Add(C.B); }
		FFileHelper::SaveArrayToFile(Bytes, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WebGPUHello"), FString(Name) + TEXT(".ppm")));
	}

	// ------------------------------------------------------------------------------------------------------------------
	// Shaders (hand-written WGSL in the RHI's container format)

	FWebGPUShaderBinding UniformBinding(uint8 Group, uint8 Binding, uint32 Bytes)
	{
		FWebGPUShaderBinding B; B.Group = Group; B.Binding = Binding; B.Kind = EWebGPUBindingKind::UniformBuffer; B.bPackedGlobals = 1; B.UniformSize = Bytes; return B;
	}

	FWebGPUShaderBinding TextureBinding(uint8 Group, uint8 Binding, uint16 Index)
	{
		FWebGPUShaderBinding B; B.Group = Group; B.Binding = Binding; B.Kind = EWebGPUBindingKind::SampledTexture; B.UEIndex = Index; return B;
	}

	FWebGPUShaderBinding SamplerBinding(uint8 Group, uint8 Binding, uint16 Index)
	{
		FWebGPUShaderBinding B; B.Group = Group; B.Binding = Binding; B.Kind = EWebGPUBindingKind::Sampler; B.UEIndex = Index; return B;
	}

	FWebGPUShaderBinding StorageBinding(uint8 Group, uint8 Binding, uint16 Index)
	{
		FWebGPUShaderBinding B; B.Group = Group; B.Binding = Binding; B.Kind = EWebGPUBindingKind::StorageBuffer; B.UEIndex = Index; return B;
	}

	// A read-only storage buffer bound through an SRV (T13's scatter source and instance data)
	FWebGPUShaderBinding StorageReadBinding(uint8 Group, uint8 Binding, uint16 Index)
	{
		FWebGPUShaderBinding B; B.Group = Group; B.Binding = Binding; B.Kind = EWebGPUBindingKind::StorageBufferRead; B.UEIndex = Index; return B;
	}

	template <typename TShaderRef>
	TShaderRef MakeShader(EWebGPUShaderStage Stage, const char* Wgsl, TArray<FWebGPUShaderBinding> Bindings = {}, TArray<FWebGPUVertexInput> Inputs = {}, const char* Entry = "main")
	{
		TArray<uint8> Code = WebGPUWriteShaderCode(Stage, Bindings, Inputs, FAnsiStringView(Entry), FAnsiStringView(Wgsl));
		// An empty optional-data trailer, as the shader compiler finalizes every shader (its size counts itself)
		const int32 OptionalDataSize = sizeof(int32);
		Code.Append(reinterpret_cast<const uint8*>(&OptionalDataSize), sizeof(OptionalDataSize));
		const FRHICreateShaderDesc Desc(Code);
		TShaderRef Shader;
		if constexpr (std::is_same_v<TShaderRef, FVertexShaderRHIRef>) { Shader = RHICreateVertexShader(Desc); }
		else if constexpr (std::is_same_v<TShaderRef, FPixelShaderRHIRef>) { Shader = RHICreatePixelShader(Desc); }
		else { Shader = RHICreateComputeShader(Desc); }
		// the RHI keys pipelines by the shader's hash, as the shader compiler sets it: by its code here, so shaders that differ
		// only in their WGSL text (T19's generated ones) get pipelines of their own
		if (Shader)
		{
			Shader->SetHash(FShaderHash(FXxHash64::HashBuffer(Code.GetData(), Code.Num())));
		}
		return Shader;
	}

	/**
	 * T28 (UE-414091): the RHI's line for a shader whose device-scope barriers (DeviceMemoryBarrier, AllMemoryBarrier) the WGSL
	 * translation wrote at workgroup scope. The shader format records that in the shader's code (WebGPUNarrowedBarriersOptionalDataKey),
	 * which the shader cache and the DDC keep, unlike the compile's messages. The line must name each such shader once per run
	 * (creating the same shader again adds none) and never a shader without the record. The lines are read on GLog, so the
	 * check runs only where LogWebGPU logs Display; elsewhere one skip line stands for it.
	 */
	void T28NarrowedBarrierReport(FRHICommandListImmediate& RHICmdList)
	{
		GCurrentTest = TEXT("T28NarrowedBarrierReport");
		struct FLines : public FOutputDevice
		{
			FCriticalSection Lock;
			TArray<FString> Lines;
			virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type, const FName&) override
			{
				if (FCString::Strstr(Text, TEXT("device-scope barrier(s) written at workgroup scope")))
				{
					FScopeLock ScopeLock(&Lock);
					Lines.Add(Text);
				}
			}
			virtual bool CanBeUsedOnAnyThread() const override { return true; }
			virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
		} Lines;
		GLog->AddOutputDevice(&Lines);
		ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&Lines); };
		// A compute shader as the shader format finalizes one: the container, its optional data (key, size, value), the data's size
		auto Make = [](const char* NarrowedReport)
		{
			TArray<uint8> Code = WebGPUWriteShaderCode(EWebGPUShaderStage::Compute, {}, {}, FAnsiStringView("main"), FAnsiStringView("@compute @workgroup_size(1) fn main() {}"));
			int32 OptionalDataSize = sizeof(int32);
			if (NarrowedReport)
			{
				const uint32 Size = uint32(FCStringAnsi::Strlen(NarrowedReport) + 1);
				Code.Add(WebGPUNarrowedBarriersOptionalDataKey);
				Code.Append(reinterpret_cast<const uint8*>(&Size), sizeof(Size));
				Code.Append(reinterpret_cast<const uint8*>(NarrowedReport), Size);
				OptionalDataSize += 1 + sizeof(Size) + Size;
			}
			Code.Append(reinterpret_cast<const uint8*>(&OptionalDataSize), sizeof(OptionalDataSize));
			return RHICreateComputeShader(FRHICreateShaderDesc(Code));
		};
		FComputeShaderRHIRef First = Make("/Engine/Private/WebGPUHelloT28.usf|MainCS|2");
		FComputeShaderRHIRef Again = Make("/Engine/Private/WebGPUHelloT28.usf|MainCS|2");
		FComputeShaderRHIRef Other = Make("/Engine/Private/WebGPUHelloT28.usf|OtherCS|1");
		FComputeShaderRHIRef Plain = Make(nullptr);
		GLog->Flush();
		Report(TEXT("T28-created"), First.IsValid() && Again.IsValid() && Other.IsValid() && Plain.IsValid(), TEXT("4 compute shaders, 3 with the report"));
		if (UE_LOG_ACTIVE(LogWebGPU, Display))
		{
			TArray<FString> Seen;
			{
				FScopeLock ScopeLock(&Lines.Lock);
				Seen = Lines.Lines;
			}
			auto Count = [&Seen](const TCHAR* What) { return Seen.FilterByPredicate([What](const FString& Line) { return Line.Contains(What); }).Num(); };
			const int32 Main = Count(TEXT("shader /Engine/Private/WebGPUHelloT28.usf|MainCS (or another shader with the same code) has 2 device-scope barrier(s)"));
			const int32 Others = Count(TEXT("shader /Engine/Private/WebGPUHelloT28.usf|OtherCS (or another shader with the same code) has 1 device-scope barrier(s)"));
			Report(TEXT("T28-named-once"), Seen.Num() == 2 && Main == 1 && Others == 1,
				FString::Printf(TEXT("%d line(s), MainCS %d, OtherCS %d (want 2, 1, 1): %s"), Seen.Num(), Main, Others, *FString::Join(Seen, TEXT(" || "))));
		}
		else
		{
			const FString Line = TEXT("WEBGPUHELLO test-skip T28-named-once skipped: LogWebGPU does not log Display here, so the RHI's lines cannot be read");
			FPlatformMisc::LocalPrint(*Line);
			UE_LOGF(LogWebGPUHello, Display, "%ls", *Line);
		}
	}

	// Positions in clip space from a vertex buffer (attribute 0, float2) and a color from the packed globals
	const char* VSPositions = R"WGSL(
struct Globals { Offset : vec4f, Color : vec4f };
@group(0) @binding(0) var<uniform> G : Globals;
struct Out { @builtin(position) Pos : vec4f, @location(0) Color : vec4f };
@vertex fn main(@location(0) P : vec3f) -> Out {
	var O : Out;
	O.Pos = vec4f(P.xy * G.Offset.w + G.Offset.xy, P.z, 1.0);
	O.Color = G.Color;
	return O;
})WGSL";

	const char* PSColor = R"WGSL(
@fragment fn main(@location(0) Color : vec4f) -> @location(0) vec4f { return Color; })WGSL";

	// A full-target quad from the vertex index, with UVs, for texture sampling
	const char* VSQuad = R"WGSL(
struct Out { @builtin(position) Pos : vec4f, @location(0) Uv : vec2f };
@vertex fn main(@builtin(vertex_index) Id : u32) -> Out {
	var Corners = array<vec2f, 6>(vec2f(0,0), vec2f(1,0), vec2f(0,1), vec2f(0,1), vec2f(1,0), vec2f(1,1));
	let C = Corners[Id];
	var O : Out;
	O.Pos = vec4f(C.x * 2.0 - 1.0, 1.0 - C.y * 2.0, 0.5, 1.0);
	O.Uv = C;
	return O;
})WGSL";

	const char* PSTexture = R"WGSL(
@group(1) @binding(0) var T : texture_2d<f32>;
@group(1) @binding(1) var S : sampler;
@fragment fn main(@location(0) Uv : vec2f) -> @location(0) vec4f { return textureSample(T, S, Uv); })WGSL";

	const char* CSFill = R"WGSL(
@group(0) @binding(0) var<storage, read_write> Data : array<u32>;
@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) Id : vec3u) {
	if (Id.x < arrayLength(&Data)) { Data[Id.x] = Id.x * 3u + 7u; }
})WGSL";

	struct FShaders
	{
		FVertexShaderRHIRef Positions, Quad;
		FPixelShaderRHIRef Color, Texture;
		FComputeShaderRHIRef Fill;
		FVertexDeclarationRHIRef Float3;
	} GShaders;

	void CreateShaders()
	{
		TArray<FWebGPUVertexInput> PositionInput;
		PositionInput.Add({ 0, 0, 3, 0 });
		GShaders.Positions = MakeShader<FVertexShaderRHIRef>(EWebGPUShaderStage::Vertex, VSPositions, { UniformBinding(0, 0, 32) }, PositionInput);
		GShaders.Color = MakeShader<FPixelShaderRHIRef>(EWebGPUShaderStage::Pixel, PSColor);
		GShaders.Quad = MakeShader<FVertexShaderRHIRef>(EWebGPUShaderStage::Vertex, VSQuad);
		GShaders.Texture = MakeShader<FPixelShaderRHIRef>(EWebGPUShaderStage::Pixel, PSTexture, { TextureBinding(1, 0, 0), SamplerBinding(1, 1, 0) });
		GShaders.Fill = MakeShader<FComputeShaderRHIRef>(EWebGPUShaderStage::Compute, CSFill, { StorageBinding(0, 0, 0) });
		FVertexDeclarationElementList Elements;
		Elements.Add(FVertexElement(0, 0, VET_Float3, 0, sizeof(FVector3f)));
		GShaders.Float3 = PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
	}

	// ------------------------------------------------------------------------------------------------------------------
	// Helpers

	FTextureRHIRef MakeTarget(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, EPixelFormat Format = PF_R8G8B8A8, FLinearColor Clear = FLinearColor::Black, int32 Samples = 1)
	{
		const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(Name, TestSize, TestSize, Format)
			.SetFlags(ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::ShaderResource)
			.SetClearValue(FClearValueBinding(Clear)).SetNumSamples(Samples).SetInitialState(ERHIAccess::RTV);
		return RHICmdList.CreateTexture(Desc);
	}

	FTextureRHIRef MakeDepth(FRHICommandListImmediate& RHICmdList)
	{
		const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(TEXT("Depth"), TestSize, TestSize, PF_DepthStencil)
			.SetFlags(ETextureCreateFlags::DepthStencilTargetable).SetClearValue(FClearValueBinding::DepthZero).SetInitialState(ERHIAccess::DSVWrite);
		return RHICmdList.CreateTexture(Desc);
	}

	TArray<FColor> Read(FRHICommandListImmediate& RHICmdList, FRHITexture* Texture)
	{
		TArray<FColor> Pixels;
		RHICmdList.ReadSurfaceData(Texture, FIntRect(0, 0, TestSize, TestSize), Pixels, FReadSurfaceDataFlags());
		return Pixels;
	}

	FColor At(const TArray<FColor>& Pixels, int32 X, int32 Y) { return Pixels.IsValidIndex(Y * TestSize + X) ? Pixels[Y * TestSize + X] : FColor(1, 2, 3, 4); }

	FBufferRHIRef MakeVertices(FRHICommandListImmediate& RHICmdList, TConstArrayView<FVector3f> Vertices)
	{
		return UE::RHIResourceUtils::CreateVertexBufferFromArray(RHICmdList, TEXT("Vertices"), Vertices);
	}

	void SetColorPipeline(FRHICommandListImmediate& RHICmdList, FRHITexture* Target, ERasterizerCullMode Cull = CM_None, bool bDepth = false, int32 Samples = 1)
	{
		FGraphicsPipelineStateInitializer Init;
		RHICmdList.ApplyCachedRenderTargets(Init);
		Init.BoundShaderState.VertexDeclarationRHI = GShaders.Float3;
		Init.BoundShaderState.VertexShaderRHI = GShaders.Positions;
		Init.BoundShaderState.PixelShaderRHI = GShaders.Color;
		Init.BlendState = TStaticBlendState<>::GetRHI();
		Init.RasterizerState = Cull == CM_CW ? TStaticRasterizerState<FM_Solid, CM_CW>::GetRHI() : (Cull == CM_CCW ? TStaticRasterizerState<FM_Solid, CM_CCW>::GetRHI() : TStaticRasterizerState<FM_Solid, CM_None>::GetRHI());
		Init.DepthStencilState = bDepth ? TStaticDepthStencilState<true, CF_Greater>::GetRHI() : TStaticDepthStencilState<false, CF_Always>::GetRHI();
		Init.PrimitiveType = PT_TriangleList;
		SetGraphicsPipelineState(RHICmdList, Init, 0);
	}

	void SetGlobals(FRHICommandListImmediate& RHICmdList, FVector4f Offset, FLinearColor Color)
	{
		const float Data[8] = { Offset.X, Offset.Y, Offset.Z, Offset.W, Color.R, Color.G, Color.B, Color.A };
		FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
		Parameters.SetShaderParameter(0, 0, sizeof(Data), Data);
		RHICmdList.SetBatchedShaderParameters(GShaders.Positions.GetReference(), Parameters);
	}

	/**
	 * T23: the RHI's one line for a wireframe fill on triangles, which WebGPU cannot draw (it fills them). The line must come
	 * exactly once, at the first draw that asks for it, also when that draw's pipeline came from a prewarm, and never for the
	 * prewarm itself, a wireframe line list or a point fill. The line and the RHI's count of prewarmed pipelines a draw has
	 * asked for (each counted once) are read on GLog, so those checks run only where LogWebGPU logs Display; elsewhere one skip
	 * line stands for them.
	 * The prewarm-key and pixel checks run everywhere: the pixels show what WebGPU draws for a wireframe fill (the triangle
	 * filled; a triangle with no area, nothing)
	 */
	void T23WireframeLine(FRHICommandListImmediate& RHICmdList)
	{
		GCurrentTest = TEXT("T23WireframeLine");
		const bool bLines = UE_LOG_ACTIVE(LogWebGPU, Display);
		struct FCount : public FOutputDevice
		{
			std::atomic<int32> Lines{ 0 };
			std::atomic<int32> Drawn{ -1 };   // the last "N of the created asked for by a draw so far" of the prewarm stats line
			virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type, const FName&) override
			{
				if (FCString::Strstr(Text, TEXT("a draw asks for a wireframe fill on triangles")))
				{
					++Lines;
				}
				if (FCString::Strstr(Text, TEXT(" of the created asked for by a draw so far")))
				{
					static const TCHAR Before[] = TEXT("skipped for a storage texture; ");
					if (const TCHAR* Found = FCString::Strstr(Text, Before))
					{
						Drawn = FCString::Atoi(Found + UE_ARRAY_COUNT(Before) - 1);
					}
				}
			}
			virtual bool CanBeUsedOnAnyThread() const override { return true; }
			virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
		} Count;
		GLog->AddOutputDevice(&Count);
		ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&Count); };
		auto Lines = [&RHICmdList, &Count]()
		{
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			GWebGPUExecutor.EnqueueAndWait([]() {});
			GLog->Flush();
			return Count.Lines.load();
		};
		// The RHI's count of prewarmed (unbound-layout) pipelines a draw has asked for, each counted once, from the prewarm stats line
		auto Drawn = [&Lines, &Count]()
		{
			Lines();
			int32 Queued = 0, Created = 0, Skipped = 0;
			WebGPUPrewarmStats(Queued, Created, Skipped);
			GLog->Flush();
			return Count.Drawn.load();
		};
		// A line check: reported only where the line can be counted (the skip line below stands for them elsewhere)
		auto LineCheck = [bLines](const TCHAR* Name, bool bPassed, const FString& Detail)
		{
			if (bLines)
			{
				Report(Name, bPassed, Detail);
			}
		};
		if (!bLines)
		{
			// Out the way Report goes, with the reason that holds here
#if NO_LOGGING
			const TCHAR* Why = TEXT("logging is compiled out in this build");
#else
			const TCHAR* Why = TEXT("LogWebGPU is below Display at run time");
#endif
			const FString Line = FString::Printf(TEXT("WEBGPUHELLO test-skip T23-lines skipped: %s, so the RHI's line and its count of prewarmed pipelines a draw has asked for cannot be read"), Why);
			FPlatformMisc::LocalPrint(*Line);
			UE_LOGF(LogWebGPUHello, Display, "%ls", *Line);
		}
		auto MakeInit = [](FRHIRasterizerState* Raster, EPrimitiveType Primitive)
		{
			FGraphicsPipelineStateInitializer Init;
			Init.BoundShaderState.VertexDeclarationRHI = GShaders.Float3;
			Init.BoundShaderState.VertexShaderRHI = GShaders.Positions;
			Init.BoundShaderState.PixelShaderRHI = GShaders.Color;
			Init.BlendState = TStaticBlendState<>::GetRHI();
			Init.RasterizerState = Raster;
			Init.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
			Init.PrimitiveType = Primitive;
			return Init;
		};
		// A prewarm of Init into an RGBA8 pass, as the PSO-cache prewarm makes one (layouts as its shaders give them with nothing
		// bound), after every draw recorded before it; returns how many pipelines it created once nothing compiles any more
		auto Prewarm = [&RHICmdList](const FGraphicsPipelineStateInitializer& Init)
		{
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			FWebGPUPrewarmDesc Desc;
			Desc.Init = Init;
			Desc.ColorFormats.Add(WebGPUTextureFormatFor(PF_R8G8B8A8, ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::ShaderResource));
			Desc.bUnboundLayouts = true;
			int32 Queued = 0, Created = 0, Skipped = 0;
			WebGPUPrewarmStats(Queued, Created, Skipped);
			const int32 CreatedBefore = Created;
			WebGPUPrewarmRenderPipeline(Desc);
			GWebGPUExecutor.EnqueueAndWait([]() {});
			for (int32 Wait = 0; Wait < 2000 && WebGPUPendingRenderPipelines() > 0; ++Wait)
			{
				FPlatformProcess::SleepNoStats(0.005f);
			}
			GWebGPUExecutor.EnqueueAndWait([]() {});
			WebGPUPrewarmStats(Queued, Created, Skipped);
			return Created - CreatedBefore;
		};
		const FVector3f Triangle[3] = { FVector3f(-0.5f, -0.5f, 0.5f), FVector3f(0.0f, 0.5f, 0.5f), FVector3f(0.5f, -0.5f, 0.5f) };
		// On the row of pixel centres at framebuffer y 128.5 (127.5 where y runs the other way): no tie rule can give it pixels
		const float CentreY = -1.0f / float(TestSize);
		const FVector3f NoArea[3] = { FVector3f(-0.5f, CentreY, 0.5f), FVector3f(0.5f, CentreY, 0.5f), FVector3f(0.5f, CentreY, 0.5f) };
		FBufferRHIRef TriangleVB = MakeVertices(RHICmdList, Triangle);
		FBufferRHIRef NoAreaVB = MakeVertices(RHICmdList, NoArea);
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T23"));
		auto Draw = [&](const FGraphicsPipelineStateInitializer& Base, FRHIBuffer* VB)
		{
			FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
			RHICmdList.BeginRenderPass(Pass, TEXT("T23"));
			FGraphicsPipelineStateInitializer Init = Base;
			RHICmdList.ApplyCachedRenderTargets(Init);
			SetGraphicsPipelineState(RHICmdList, Init, 0);
			SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 0, 0, 1));
			RHICmdList.SetStreamSource(0, VB, 0);
			RHICmdList.DrawPrimitive(0, 1, 1);
			RHICmdList.EndRenderPass();
		};
		FRHIRasterizerState* Wireframe = TStaticRasterizerState<FM_Wireframe, CM_None>::GetRHI();
		// (a) the prewarm of a wireframe triangle pipeline no test has drawn: it creates it and prints nothing
		const int32 WireMade = Prewarm(MakeInit(Wireframe, PT_TriangleList));
		Report(TEXT("T23-a-prewarm-created"), WireMade == 1, FString::Printf(TEXT("wireframe triangle prewarm created %d"), WireMade));
		const int32 AfterPrewarm = Lines();
		LineCheck(TEXT("T23-a-prewarm-lines"), AfterPrewarm == 0, FString::Printf(TEXT("lines %d"), AfterPrewarm));
		// (b) a wireframe line list prints nothing
		Draw(MakeInit(Wireframe, PT_LineList), TriangleVB);
		const int32 AfterLineList = Lines();
		LineCheck(TEXT("T23-b-line-list"), AfterLineList == 0, FString::Printf(TEXT("lines %d"), AfterLineList));
		// A wireframe point list prints nothing
		Draw(MakeInit(Wireframe, PT_PointList), TriangleVB);
		const int32 AfterPointList = Lines();
		LineCheck(TEXT("T23-b-point-list"), AfterPointList == 0, FString::Printf(TEXT("lines %d"), AfterPointList));
		// The key: a prewarm of the line-list pipeline only (b) drew creates nothing, so the test's prewarm builds a draw's key
		// and (a)'s pipeline is the one (d) draws
		const int32 KeyMade = Prewarm(MakeInit(Wireframe, PT_LineList));
		Report(TEXT("T23-prewarm-key"), KeyMade == 0, FString::Printf(TEXT("a prewarm of the pipeline (b) drew created %d (0: it has the draw's key)"), KeyMade));
		// (c) a point fill on triangles prints nothing
		Draw(MakeInit(TStaticRasterizerState<FM_Point, CM_None>::GetRHI(), PT_TriangleList), TriangleVB);
		const int32 AfterPoint = Lines();
		LineCheck(TEXT("T23-c-point-fill"), AfterPoint == 0, FString::Printf(TEXT("lines %d"), AfterPoint));
		// (d) two draws of (a)'s prewarmed pipeline: one line in all, and the first draw is the one that uses (a)'s pipeline (the
		// RHI's count of prewarmed pipelines a draw has asked for, each counted once, rises by 1, then by 0); the first is read back
		// (WebGPU fills it)
		const int32 DrawnBefore = Drawn();
		Draw(MakeInit(Wireframe, PT_TriangleList), TriangleVB);
		const int32 AfterFirst = Lines();
		const int32 DrawnFirst = Drawn();
		const TArray<FColor> Filled = Read(RHICmdList, Target);
		Draw(MakeInit(Wireframe, PT_TriangleList), TriangleVB);
		const int32 AfterSecond = Lines();
		const int32 DrawnSecond = Drawn();
		LineCheck(TEXT("T23-d-prewarmed-draws"), AfterFirst == 1 && AfterSecond == 1, FString::Printf(TEXT("lines after the first draw %d, after the second %d"), AfterFirst, AfterSecond));
		LineCheck(TEXT("T23-d-cache-hit"), DrawnBefore >= 0 && DrawnFirst - DrawnBefore == 1 && DrawnSecond - DrawnFirst == 0,
			FString::Printf(TEXT("prewarmed pipelines a draw asked for: %d before, +%d after the first draw, +%d after the second"), DrawnBefore, DrawnFirst - DrawnBefore, DrawnSecond - DrawnFirst));
		const FColor Inside = At(Filled, 128, 140), Outside = At(Filled, 5, 5);
		Report(TEXT("T23-fill-pixels"), Near(Inside, FColor(255, 0, 0, 255)) && Near(Outside, FColor(0, 0, 0, 255)),
			FString::Printf(TEXT("inside %s outside %s (WebGPU fills a wireframe triangle)"), *ColorText(Inside), *ColorText(Outside)));
		// A triangle with no area (as the batched depth-biased debug lines are drawn) leaves the clear colour
		Draw(MakeInit(Wireframe, PT_TriangleList), NoAreaVB);
		const TArray<FColor> Empty = Read(RHICmdList, Target);
		int32 Pixels = 0;
		for (const FColor& Pixel : Empty)
		{
			Pixels += Near(Pixel, FColor(0, 0, 0, 255)) ? 0 : 1;
		}
		Report(TEXT("T23-zero-area"), Empty.Num() == TestSize * TestSize && Pixels == 0,
			FString::Printf(TEXT("%d of %d pixels not black (a zero-area triangle draws nothing)"), Pixels, Empty.Num()));
	}

	// ------------------------------------------------------------------------------------------------------------------
	// Tests

	void T1Clear(FRHICommandListImmediate& RHICmdList)
	{
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T1"), PF_R8G8B8A8, FLinearColor(0.0f, 0.5f, 1.0f, 1.0f));
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, TEXT("T1"));
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor C = At(Pixels, 10, 10);
		Report(TEXT("T1-clear"), Near(C, FColor(0, 128, 255, 255), 2), ColorText(C));
		SaveImage(TEXT("T1"), Pixels, TestSize, TestSize);
	}

	FTextureRHIRef GTriangleTarget;

	void DrawTriangle(FRHICommandListImmediate& RHICmdList, FRHITexture* Target, ERenderTargetActions Actions = ERenderTargetActions::Clear_Store)
	{
		const FVector3f Vertices[3] = { FVector3f(-0.5f, -0.5f, 0.5f), FVector3f(0.0f, 0.5f, 0.5f), FVector3f(0.5f, -0.5f, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FRHIRenderPassInfo Pass(Target, Actions);
		RHICmdList.BeginRenderPass(Pass, TEXT("Triangle"));
		SetColorPipeline(RHICmdList, Target);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 0, 0, 1));
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 1, 1);
		RHICmdList.EndRenderPass();
	}

	void T2Triangle(FRHICommandListImmediate& RHICmdList)
	{
		GTriangleTarget = MakeTarget(RHICmdList, TEXT("T2"), PF_R8G8B8A8, FLinearColor(0, 0, 0, 1));
		DrawTriangle(RHICmdList, GTriangleTarget);
		const TArray<FColor> Pixels = Read(RHICmdList, GTriangleTarget);
		const FColor Center = At(Pixels, 128, 128), Corner = At(Pixels, 5, 5);
		Report(TEXT("T2-triangle"), Near(Center, FColor(255, 0, 0, 255)) && Near(Corner, FColor(0, 0, 0, 255)), FString::Printf(TEXT("center %s corner %s"), *ColorText(Center), *ColorText(Corner)));
		SaveImage(TEXT("T2"), Pixels, TestSize, TestSize);
	}

	void T3Winding(FRHICommandListImmediate& RHICmdList)
	{
		// Left: clockwise on screen. Right: counter-clockwise. CM_CW culls the clockwise one: D3D12 sets FrontCounterClockwise
		// and maps CM_CW to D3D12_CULL_MODE_BACK, as the RHI does (this test predated it)
		const FVector3f Vertices[6] = {
			FVector3f(-0.9f, -0.5f, 0.5f), FVector3f(-0.5f, 0.5f, 0.5f), FVector3f(-0.1f, -0.5f, 0.5f),
			FVector3f(0.1f, -0.5f, 0.5f), FVector3f(0.9f, -0.5f, 0.5f), FVector3f(0.5f, 0.5f, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T3"));
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, TEXT("T3"));
		SetColorPipeline(RHICmdList, Target, CM_CW);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(0, 1, 0, 1));
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor Left = At(Pixels, 64, 140), Right = At(Pixels, 192, 140);
		Report(TEXT("T3-winding"), Near(Left, FColor(0, 0, 0, 255)) && Near(Right, FColor(0, 255, 0, 255)), FString::Printf(TEXT("cw %s ccw %s"), *ColorText(Left), *ColorText(Right)));
		SaveImage(TEXT("T3"), Pixels, TestSize, TestSize);
	}

	void T4Depth(FRHICommandListImmediate& RHICmdList)
	{
		// Reversed Z, compare greater: the near quad (z 0.75) wins over a far one (z 0.25) drawn before and after it;
		// the second far draw fails its equal depth everywhere, so the far-only area keeps the first draw's red
		auto Quad = [](float X0, float X1, float Z) { return TArray<FVector3f>{ FVector3f(X0, -0.5f, Z), FVector3f(X0, 0.5f, Z), FVector3f(X1, -0.5f, Z), FVector3f(X1, -0.5f, Z), FVector3f(X0, 0.5f, Z), FVector3f(X1, 0.5f, Z) }; };
		TArray<FVector3f> Vertices = Quad(-0.8f, 0.4f, 0.25f);
		Vertices.Append(Quad(-0.4f, 0.8f, 0.75f));
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T4"));
		FTextureRHIRef Depth = MakeDepth(RHICmdList);
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store, Depth, EDepthStencilTargetActions::ClearDepthStencil_StoreDepthStencil);
		RHICmdList.BeginRenderPass(Pass, TEXT("T4"));
		SetColorPipeline(RHICmdList, Target, CM_None, true);
		RHICmdList.SetStreamSource(0, VB, 0);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 0, 0, 1));
		RHICmdList.DrawPrimitive(0, 2, 1);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(0, 1, 0, 1));
		RHICmdList.DrawPrimitive(6, 2, 1);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(0, 0, 1, 1));
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor FarOnly = At(Pixels, 50, 128), Overlap = At(Pixels, 128, 128), NearOnly = At(Pixels, 210, 128);
		Report(TEXT("T4-depth"), Near(FarOnly, FColor(255, 0, 0, 255)) && Near(Overlap, FColor(0, 255, 0, 255)) && Near(NearOnly, FColor(0, 255, 0, 255)),
			FString::Printf(TEXT("far %s overlap %s near %s"), *ColorText(FarOnly), *ColorText(Overlap), *ColorText(NearOnly)));
		SaveImage(TEXT("T4"), Pixels, TestSize, TestSize);
	}

	FTextureRHIRef MakeChecker(FRHICommandListImmediate& RHICmdList, int32 Cells)
	{
		const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(TEXT("Checker"), Cells, Cells, PF_R8G8B8A8)
			.SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask).SetInitActionInitializer();
		FRHITextureInitializer Initializer = RHICmdList.CreateTextureInitializer(Desc);
		FRHITextureSubresourceInitializer Mip = Initializer.GetTexture2DSubresource(0);
		for (int32 Y = 0; Y < Cells; ++Y)
		{
			for (int32 X = 0; X < Cells; ++X)
			{
				const FColor C = ((X + Y) & 1) ? FColor(255, 255, 255, 255) : FColor(255, 0, 255, 255);
				FMemory::Memcpy(static_cast<uint8*>(Mip.Data) + Y * Mip.Stride + X * 4, &C, 4);
			}
		}
		return Initializer.Finalize();
	}

	void DrawTextured(FRHICommandListImmediate& RHICmdList, FRHITexture* Target, FRHITexture* Source, FRHISamplerState* Sampler)
	{
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, TEXT("Textured"));
		FGraphicsPipelineStateInitializer Init;
		RHICmdList.ApplyCachedRenderTargets(Init);
		Init.BoundShaderState.VertexDeclarationRHI = PipelineStateCache::GetOrCreateVertexDeclaration(FVertexDeclarationElementList());
		Init.BoundShaderState.VertexShaderRHI = GShaders.Quad;
		Init.BoundShaderState.PixelShaderRHI = GShaders.Texture;
		Init.BlendState = TStaticBlendState<>::GetRHI();
		Init.RasterizerState = TStaticRasterizerState<>::GetRHI();
		Init.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
		Init.PrimitiveType = PT_TriangleList;
		SetGraphicsPipelineState(RHICmdList, Init, 0);
		FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
		Parameters.SetShaderTexture(0, Source);
		Parameters.SetShaderSampler(0, Sampler);
		RHICmdList.SetBatchedShaderParameters(GShaders.Texture.GetReference(), Parameters);
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderPass();
	}

	void T12DepthSample(FRHICommandListImmediate& RHICmdList)
	{
		// A depth buffer written by a draw (quad at z 0.75, cleared to 0), then sampled as a float texture: what the mobile
		// renderer's fog, decals and the texture visualizer do with the scene depth
		auto Quad = [](float X0, float X1, float Z) { return TArray<FVector3f>{ FVector3f(X0, -0.5f, Z), FVector3f(X0, 0.5f, Z), FVector3f(X1, -0.5f, Z), FVector3f(X1, -0.5f, Z), FVector3f(X0, 0.5f, Z), FVector3f(X1, 0.5f, Z) }; };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Quad(-0.5f, 0.5f, 0.75f));
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T12"));
		const FRHITextureCreateDesc DepthDesc = FRHITextureCreateDesc::Create2D(TEXT("T12Depth"), TestSize, TestSize, PF_DepthStencil)
			.SetFlags(ETextureCreateFlags::DepthStencilTargetable | ETextureCreateFlags::ShaderResource).SetClearValue(FClearValueBinding::DepthZero).SetInitialState(ERHIAccess::DSVWrite);
		FTextureRHIRef Depth = RHICmdList.CreateTexture(DepthDesc);
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store, Depth, EDepthStencilTargetActions::ClearDepthStencil_StoreDepthStencil);
		RHICmdList.BeginRenderPass(Pass, TEXT("T12"));
		SetColorPipeline(RHICmdList, Target, CM_None, true);
		RHICmdList.SetStreamSource(0, VB, 0);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 1, 1, 1));
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderPass();
		RHICmdList.Transition(FRHITransitionInfo(Depth, ERHIAccess::DSVWrite, ERHIAccess::SRVGraphics));
		FTextureRHIRef Shown = MakeTarget(RHICmdList, TEXT("T12Shown"));
		DrawTextured(RHICmdList, Shown, Depth, TStaticSamplerState<SF_Point>::GetRHI());
		const TArray<FColor> Pixels = Read(RHICmdList, Shown);
		const FColor Center = At(Pixels, 128, 128), Corner = At(Pixels, 5, 5);
		Report(TEXT("T12-depth-sample"), FMath::Abs(int32(Center.R) - 191) <= 3 && Corner.R == 0,
			FString::Printf(TEXT("center %s corner %s"), *ColorText(Center), *ColorText(Corner)));
		SaveImage(TEXT("T12"), Pixels, TestSize, TestSize);
	}

	void T5Texture(FRHICommandListImmediate& RHICmdList)
	{
		FTextureRHIRef Checker = MakeChecker(RHICmdList, 4);
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T5"));
		DrawTextured(RHICmdList, Target, Checker, TStaticSamplerState<SF_Point>::GetRHI());
		TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor Cell00 = At(Pixels, 32, 32), Cell10 = At(Pixels, 96, 32);
		const bool bPoint = Near(Cell00, FColor(255, 0, 255, 255)) && Near(Cell10, FColor(255, 255, 255, 255));
		SaveImage(TEXT("T5"), Pixels, TestSize, TestSize);
		DrawTextured(RHICmdList, Target, Checker, TStaticSamplerState<SF_Bilinear>::GetRHI());
		Pixels = Read(RHICmdList, Target);
		const FColor Edge = At(Pixels, 64, 32); // between two cells: green blends to about half
		const bool bLinear = Edge.G > 60 && Edge.G < 200;
		Report(TEXT("T5-texture"), bPoint && bLinear, FString::Printf(TEXT("point %s %s linear edge %s"), *ColorText(Cell00), *ColorText(Cell10), *ColorText(Edge)));
	}

	void T6Uniforms(FRHICommandListImmediate& RHICmdList)
	{
		const FVector3f Vertices[6] = { FVector3f(-1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, 1, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T6"));
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, TEXT("T6"));
		SetColorPipeline(RHICmdList, Target);
		RHICmdList.SetStreamSource(0, VB, 0);
		const FLinearColor Colors[4] = { FLinearColor(1, 0, 0, 1), FLinearColor(0, 1, 0, 1), FLinearColor(0, 0, 1, 1), FLinearColor(1, 1, 0, 1) };
		const FVector2f Offsets[4] = { FVector2f(-0.5f, 0.5f), FVector2f(0.5f, 0.5f), FVector2f(-0.5f, -0.5f), FVector2f(0.5f, -0.5f) };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			SetGlobals(RHICmdList, FVector4f(Offsets[Index].X, Offsets[Index].Y, 0, 0.5f), Colors[Index]);
			RHICmdList.DrawPrimitive(0, 2, 1);
		}
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor TL = At(Pixels, 64, 64), TR = At(Pixels, 192, 64), BL = At(Pixels, 64, 192), BR = At(Pixels, 192, 192);
		Report(TEXT("T6-uniforms"), Near(TL, FColor(255, 0, 0, 255)) && Near(TR, FColor(0, 255, 0, 255)) && Near(BL, FColor(0, 0, 255, 255)) && Near(BR, FColor(255, 255, 0, 255)),
			FString::Printf(TEXT("%s %s %s %s"), *ColorText(TL), *ColorText(TR), *ColorText(BL), *ColorText(BR)));
		SaveImage(TEXT("T6"), Pixels, TestSize, TestSize);
	}

	void T7Compute(FRHICommandListImmediate& RHICmdList)
	{
		constexpr uint32 Count = 1000;
		const FRHIBufferCreateDesc Desc = FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("ComputeOut"), Count)
			.AddUsage(BUF_UnorderedAccess | BUF_ShaderResource).SetInitialState(ERHIAccess::UAVCompute);
		FBufferRHIRef Buffer = RHICmdList.CreateBuffer(Desc);
		FUnorderedAccessViewRHIRef UAV = RHICmdList.CreateUnorderedAccessView(Buffer, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Buffer));
		SetComputePipelineState(RHICmdList, GShaders.Fill.GetReference());
		FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
		Parameters.SetUAVParameter(0, UAV);
		RHICmdList.SetBatchedShaderParameters(GShaders.Fill.GetReference(), Parameters);
		RHICmdList.DispatchComputeShader(FMath::DivideAndRoundUp(Count, 64u), 1, 1);
		const uint32* Data = static_cast<const uint32*>(RHICmdList.LockBuffer(Buffer, 0, Count * sizeof(uint32), RLM_ReadOnly));
		bool bOk = Data != nullptr;
		uint32 Bad = 0;
		for (uint32 Index = 0; bOk && Index < Count; ++Index)
		{
			if (Data[Index] != Index * 3 + 7) { bOk = false; Bad = Index; }
		}
		const uint32 Last = Data ? Data[Count - 1] : 0;
		RHICmdList.UnlockBuffer(Buffer);
		Report(TEXT("T7-compute"), bOk, FString::Printf(TEXT("last=%u first_bad=%u"), Last, Bad));
	}

	void T8Copies(FRHICommandListImmediate& RHICmdList)
	{
		// RHICopyTexture of a region, then RHIUpdateTexture2D with a row pitch that is not 256-aligned
		FTextureRHIRef Checker = MakeChecker(RHICmdList, 8);
		const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(TEXT("T8Copy"), 16, 16, PF_R8G8B8A8)
			.SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::CopyDest);
		FTextureRHIRef Dest = RHICmdList.CreateTexture(Desc);
		FRHICopyTextureInfo Copy;
		Copy.Size = FIntVector(4, 4, 1);
		Copy.SourcePosition = FIntVector(1, 0, 0);
		Copy.DestPosition = FIntVector(8, 8, 0);
		RHICmdList.CopyTexture(Checker, Dest, Copy);
		const uint32 Pitch = 3 * 4 + 5; // 17 bytes per row
		TArray<uint8> Rows; Rows.SetNumZeroed(Pitch * 3);
		for (int32 Y = 0; Y < 3; ++Y) { for (int32 X = 0; X < 3; ++X) { uint8* P = Rows.GetData() + Y * Pitch + X * 4; P[0] = 10; P[1] = 200; P[2] = 30; P[3] = 255; } }
		RHICmdList.UpdateTexture2D(Dest, 0, FUpdateTextureRegion2D(0, 0, 0, 0, 3, 3), Pitch, Rows.GetData());
		TArray<FColor> Pixels;
		RHICmdList.ReadSurfaceData(Dest, FIntRect(0, 0, 16, 16), Pixels, FReadSurfaceDataFlags());
		const FColor Copied = Pixels.IsValidIndex(8 * 16 + 8) ? Pixels[8 * 16 + 8] : FColor();
		const FColor Updated = Pixels.IsValidIndex(2 * 16 + 2) ? Pixels[2 * 16 + 2] : FColor();
		// Source texel (1,0) of the checker is white
		Report(TEXT("T8-copies"), Near(Copied, FColor(255, 255, 255, 255)) && Near(Updated, FColor(10, 200, 30, 255)), FString::Printf(TEXT("copied %s updated %s"), *ColorText(Copied), *ColorText(Updated)));
	}

	void T9Msaa(FRHICommandListImmediate& RHICmdList)
	{
		FTextureRHIRef Msaa = MakeTarget(RHICmdList, TEXT("T9Msaa"), PF_R8G8B8A8, FLinearColor::Black, 4);
		const FRHITextureCreateDesc ResolveDesc = FRHITextureCreateDesc::Create2D(TEXT("T9Resolve"), TestSize, TestSize, PF_R8G8B8A8)
			.SetFlags(ETextureCreateFlags::ResolveTargetable | ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::ResolveDst);
		FTextureRHIRef Resolve = RHICmdList.CreateTexture(ResolveDesc);
		const FVector3f Vertices[3] = { FVector3f(-0.5f, -0.5f, 0.5f), FVector3f(0.0f, 0.5f, 0.5f), FVector3f(0.5f, -0.5f, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FRHIRenderPassInfo Pass(Msaa, ERenderTargetActions::Clear_Resolve, Resolve);
		RHICmdList.BeginRenderPass(Pass, TEXT("T9"));
		SetColorPipeline(RHICmdList, Msaa);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 1, 1, 1));
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 1, 1);
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Resolve);
		int32 Partial = 0;
		for (const FColor& C : Pixels) { Partial += (C.R > 20 && C.R < 235) ? 1 : 0; }
		const FColor Center = At(Pixels, 128, 128);
		Report(TEXT("T9-msaa"), Near(Center, FColor(255, 255, 255, 255)) && Partial > 50, FString::Printf(TEXT("center %s edge pixels %d"), *ColorText(Center), Partial));
		SaveImage(TEXT("T9"), Pixels, TestSize, TestSize);
	}

	void T10Draws(FRHICommandListImmediate& RHICmdList)
	{
		const FVector3f Vertices[6] = { FVector3f(-1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, 1, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T10"));
		const double Start = FPlatformTime::Seconds();
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, TEXT("T10"));
		SetColorPipeline(RHICmdList, Target);
		RHICmdList.SetStreamSource(0, VB, 0);
		for (int32 Index = 0; Index < 1000; ++Index)
		{
			const int32 X = Index % 40, Y = Index / 40;
			const float CellSize = 2.0f / 40.0f;
			SetGlobals(RHICmdList, FVector4f(-1.0f + CellSize * (X + 0.5f), 1.0f - CellSize * (Y + 0.5f), 0, CellSize * 0.4f), FLinearColor(float(X) / 39.0f, float(Y) / 24.0f, 1, 1));
			RHICmdList.DrawPrimitive(0, 2, 1);
		}
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const double Seconds = FPlatformTime::Seconds() - Start;
		// Cell (0,0) is blue, cell (39,24) is white
		const FColor First = At(Pixels, 3, 3), Last = At(Pixels, int32(TestSize * (39.5f / 40.0f)), int32(TestSize * (24.5f / 40.0f)));
		Report(TEXT("T10-draws"), Near(First, FColor(0, 0, 255, 255), 4) && Near(Last, FColor(255, 255, 255, 255), 4), FString::Printf(TEXT("1000 draws %.1f ms first %s last %s"), Seconds * 1000.0, *ColorText(First), *ColorText(Last)));
		SaveImage(TEXT("T10"), Pixels, TestSize, TestSize);
	}

	void T11BC1(FRHICommandListImmediate& RHICmdList)
	{
		if (!GPixelFormats[PF_DXT1].Supported)
		{
			Report(TEXT("T11-bc1"), true, TEXT("skipped: no texture-compression-bc"));
			return;
		}
		// 8x8 BC1: four blocks, color0 red (565 0xF800), color1 blue (0x001F), all indices 0 -> red
		const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(TEXT("BC1"), 8, 8, PF_DXT1)
			.SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask).SetInitActionInitializer();
		FRHITextureInitializer Initializer = RHICmdList.CreateTextureInitializer(Desc);
		FRHITextureSubresourceInitializer Mip = Initializer.GetTexture2DSubresource(0);
		const uint8 Block[8] = { 0x00, 0xF8, 0x1F, 0x00, 0, 0, 0, 0 };
		for (int32 Index = 0; Index < 4; ++Index) { FMemory::Memcpy(static_cast<uint8*>(Mip.Data) + Index * 8, Block, 8); }
		FTextureRHIRef BC1 = Initializer.Finalize();
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T11"));
		DrawTextured(RHICmdList, Target, BC1, TStaticSamplerState<SF_Point>::GetRHI());
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor C = At(Pixels, 128, 128);
		Report(TEXT("T11-bc1"), Near(C, FColor(255, 0, 0, 255), 4), ColorText(C));
	}

	/**
	 * T29 (UE-415364): ReadSurfaceData and ReadSurfaceFloatData of block-compressed textures (BC1-BC7; ASTC with -WebGPUASTC
	 * or on an adapter without BC). Before the fix the RHI read the readback's blocks as if each were one pixel: a W x H read
	 * walked W*H*BlockBytes bytes of a W/4*H/4*BlockBytes array (16x past it for 4x4 blocks), so it returned wrong colours or
	 * crashed. Every texture below is made of blocks whose decoded texels are exact (per block colours, plus in-block index
	 * patterns for BC1-BC5 and BC7), and every texel read is compared: full reads, a read not aligned to blocks, mip 1, array
	 * slice 1, sRGB, the 1024x1024 PF_DXT1 read of the bug (last: before the fix it can trap), and the float reads
	 */
	namespace T29
	{
		struct FBits
		{
			uint8 Bytes[16] = {};
			void Put(uint32 Bit, uint32 Count, uint64 Value)
			{
				for (uint32 Index = 0; Index < Count; ++Index)
				{
					if ((Value >> Index) & 1) { Bytes[(Bit + Index) >> 3] |= uint8(1u << ((Bit + Index) & 7)); }
				}
			}
		};

		uint8 Expand5(uint32 V) { return uint8((V << 3) | (V >> 2)); }
		uint8 Expand6(uint32 V) { return uint8((V << 2) | (V >> 4)); }
		// a block's endpoint colour from its position and the texture's seed: R5 >= 1, so color0 > color1 (0) and BC1 is in 4-colour mode
		uint32 R5(int32 BX, int32 BY, int32 Seed) { return 1 + uint32(BX * 3 + BY + Seed) % 31; }
		uint32 G6(int32 BX, int32 BY, int32 Seed) { return uint32(BY * 5 + BX + Seed) % 64; }
		uint32 B5(int32 BX, int32 BY, int32 Seed) { return uint32(BX + BY * 2 + Seed) % 32; }
		uint8 A8(int32 BX, int32 BY, int32 Seed) { return uint8(40 + (BX * 13 + BY * 7 + Seed) % 200); }
		uint8 C7(int32 BX, int32 BY, int32 Seed, int32 Channel) { return uint8((BX * (5 + Channel) + BY * (3 + 2 * Channel) + Seed * (Channel + 1)) % 128); }
		uint32 E10(int32 BX, int32 BY, int32 Seed, int32 Channel) { return Channel == 0 ? 495u : 40u + uint32(BX * (37 + Channel) + BY * (53 - Channel) + Seed) % 900; }   // 495: 1.0; 40 and up: no half denormals

		void ColorBlock(uint8* Out, int32 BX, int32 BY, int32 Seed)
		{
			const uint16 C0 = uint16((R5(BX, BY, Seed) << 11) | (G6(BX, BY, Seed) << 5) | B5(BX, BY, Seed)), C1 = 0;
			uint32 Indices = 0;
			for (int32 T = 0; T < 16; ++T) { Indices |= uint32(((T & 3) + (T >> 2)) & 1) << (2 * T); }   // checkerboard of color0 / color1
			FMemory::Memcpy(Out, &C0, 2); FMemory::Memcpy(Out + 2, &C1, 2); FMemory::Memcpy(Out + 4, &Indices, 4);
		}
		/** BC3 alpha / BC4 / BC5 channel block: endpoint0 V, endpoint1 0, index 1 (endpoint1) on the block's diagonal */
		void ChannelBlock(uint8* Out, uint8 V)
		{
			FBits Bits; Bits.Put(0, 8, V); Bits.Put(8, 8, 0);
			for (int32 T = 0; T < 16; ++T) { Bits.Put(16 + 3 * T, 3, (T & 3) == (T >> 2) ? 1 : 0); }
			FMemory::Memcpy(Out, Bits.Bytes, 8);
		}

		/** One block of Format at block (BX, BY) */
		void MakeBlock(EPixelFormat Format, uint8* Out, int32 BX, int32 BY, int32 Seed)
		{
			switch (Format)
			{
			case PF_DXT1: ColorBlock(Out, BX, BY, Seed); break;
			case PF_DXT3:
			{
				uint64 Alpha = 0;
				for (int32 T = 0; T < 16; ++T) { Alpha |= uint64(T) << (4 * T); }
				FMemory::Memcpy(Out, &Alpha, 8); ColorBlock(Out + 8, BX, BY, Seed); break;
			}
			case PF_DXT5: ChannelBlock(Out, A8(BX, BY, Seed)); ColorBlock(Out + 8, BX, BY, Seed); break;
			case PF_BC4: ChannelBlock(Out, A8(BX, BY, Seed)); break;
			case PF_BC5: ChannelBlock(Out, A8(BX, BY, Seed)); ChannelBlock(Out + 8, A8(BY, BX, Seed + 3)); break;
			case PF_BC7:
			{
				// mode 6: one subset, RGBA 7.7.7.7 endpoints with a p-bit each, 4-bit indices; endpoint1 black, alpha 255
				FBits Bits; Bits.Put(6, 1, 1);
				for (int32 C = 0; C < 4; ++C) { Bits.Put(7 + 14 * C, 7, C == 3 ? 100 + C7(BX, BY, Seed, C) % 27 : C7(BX, BY, Seed, C)); Bits.Put(14 + 14 * C, 7, C == 3 ? 127 : 0); }
				Bits.Put(63, 1, 1); Bits.Put(64, 1, 1);
				for (int32 T = 1; T < 16; ++T) { Bits.Put(68 + 4 * (T - 1), 4, (((T & 3) + (T >> 2)) & 1) ? 15 : 0); }   // texel 0 (the anchor, 3 bits) is 0
				FMemory::Memcpy(Out, Bits.Bytes, 16); break;
			}
			case PF_BC6H:
			{
				// mode 11: one region, 10-bit endpoints untransformed, all indices 0: the texels are endpoint 0
				FBits Bits; Bits.Put(0, 5, 0x03);
				for (int32 C = 0; C < 3; ++C) { Bits.Put(5 + 10 * C, 10, E10(BX, BY, Seed, C)); }
				FMemory::Memcpy(Out, Bits.Bytes, 16); break;
			}
			default:
			{
				// ASTC void-extent block (LDR): a constant UNORM16 colour, V * 257 so the 8-bit decode is V
				const uint64 Low = 0xFFFFFFFFFFFFFDFCull;
				const uint16 Rgba[4] = { uint16(Expand5(R5(BX, BY, Seed)) * 257), uint16(Expand6(G6(BX, BY, Seed)) * 257), uint16(Expand5(B5(BX, BY, Seed)) * 257), uint16(A8(BX, BY, Seed) * 257) };
				FMemory::Memcpy(Out, &Low, 8); FMemory::Memcpy(Out + 8, Rgba, 8); break;
			}
			}
		}

		bool IsASTC(EPixelFormat Format) { return Format >= PF_ASTC_4x4 && Format <= PF_ASTC_12x12; }

		/** The texel (X, Y) decodes to, as ReadSurfaceData returns it (BC4 as an R8 read: grey, opaque; BC5 as R8G8) */
		FColor Expected(EPixelFormat Format, int32 X, int32 Y, int32 Seed)
		{
			const int32 BW = GPixelFormats[Format].BlockSizeX, BH = GPixelFormats[Format].BlockSizeY;
			const int32 BX = X / BW, BY = Y / BH, T = (Y % BH) * 4 + (X % BW);
			const bool bOdd = (((X % BW) + (Y % BH)) & 1) != 0;
			const bool bDiagonal = (X % BW) == (Y % BH);
			const FColor Color(Expand5(R5(BX, BY, Seed)), Expand6(G6(BX, BY, Seed)), Expand5(B5(BX, BY, Seed)), 255);
			const FColor Black(0, 0, 0, 255);
			switch (Format)
			{
			case PF_DXT1: return bOdd ? Black : Color;
			case PF_DXT3: { FColor C = bOdd ? Black : Color; C.A = uint8(T * 17); return C; }
			case PF_DXT5: { FColor C = bOdd ? Black : Color; C.A = bDiagonal ? 0 : A8(BX, BY, Seed); return C; }
			case PF_BC4: { const uint8 R = bDiagonal ? 0 : A8(BX, BY, Seed); return FColor(R, R, R, 255); }
			case PF_BC5: return FColor(bDiagonal ? 0 : A8(BX, BY, Seed), bDiagonal ? 0 : A8(BY, BX, Seed + 3), 0, 255);
			case PF_BC7:
			{
				if (bOdd) { return FColor(1, 1, 1, 255); }
				auto E = [&](int32 C) { return uint8((uint32(C == 3 ? 100 + C7(BX, BY, Seed, C) % 27 : C7(BX, BY, Seed, C)) << 1) | 1); };
				return FColor(E(0), E(1), E(2), E(3));
			}
			case PF_BC6H:
			{
				auto H = [&](int32 C) { FFloat16 F; F.Encoded = uint16(((E10(BX, BY, Seed, C) * 64 + 32) * 31) >> 6); return F.GetFloat(); };
				return FLinearColor(H(0), H(1), H(2), 1.0f).QuantizeRound();
			}
			default: return FColor(Color.R, Color.G, Color.B, A8(BX, BY, Seed));
			}
		}

		FTextureRHIRef Make(FRHICommandListImmediate& RHICmdList, EPixelFormat Format, int32 Size, int32 Mips, int32 Slices, bool bSRGB, int32 Seed)
		{
			const FPixelFormatInfo& Info = GPixelFormats[Format];
			const TCHAR* Name = TEXT("T29BC");
			FRHITextureCreateDesc Desc = Slices > 1 ? FRHITextureCreateDesc::Create2DArray(Name, FIntPoint(Size, Size), uint16(Slices), Format) : FRHITextureCreateDesc::Create2D(Name, Size, Size, Format);
			Desc.SetNumMips(uint8(Mips)).SetFlags(ETextureCreateFlags::ShaderResource | (bSRGB ? ETextureCreateFlags::SRGB : ETextureCreateFlags::None))
				.SetInitialState(ERHIAccess::SRVMask).SetInitActionInitializer();
			FRHITextureInitializer Initializer = RHICmdList.CreateTextureInitializer(Desc);
			for (int32 Slice = 0; Slice < Slices; ++Slice)
			{
				for (int32 Mip = 0; Mip < Mips; ++Mip)
				{
					FRHITextureSubresourceInitializer Sub = Slices > 1 ? Initializer.GetTexture2DArraySubresource(Slice, Mip) : Initializer.GetTexture2DSubresource(Mip);
					const int32 MipSize = FMath::Max(Size >> Mip, 1);
					const int32 Columns = FMath::DivideAndRoundUp(MipSize, int32(Info.BlockSizeX)), Rows = FMath::DivideAndRoundUp(MipSize, int32(Info.BlockSizeY));
					for (int32 BY = 0; BY < Rows; ++BY)
					{
						for (int32 BX = 0; BX < Columns; ++BX)
						{
							MakeBlock(Format, static_cast<uint8*>(Sub.Data) + uint64(BY) * Sub.Stride + uint64(BX) * Info.BlockBytes, BX, BY, Seed + Mip * 17 + Slice * 29);
						}
					}
				}
			}
			return Initializer.Finalize();
		}

		/** Reads Rect of (Mip, Slice) and compares every texel; one line per case */
		void Check(FRHICommandListImmediate& RHICmdList, const FString& Case, FRHITexture* Texture, EPixelFormat Format, FIntRect Rect, int32 Mip, int32 Slice, int32 Seed, int32 Tolerance)
		{
			TArray<FColor> Pixels;
			FReadSurfaceDataFlags Flags;
			Flags.SetMip(uint8(Mip));
			Flags.SetArrayIndex(Slice);
			const double Start = FPlatformTime::Seconds();
			RHICmdList.ReadSurfaceData(Texture, Rect, Pixels, Flags);
			const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
			const int32 Count = Rect.Width() * Rect.Height();
			int32 Bad = 0, FirstBad = -1;
			FColor Got(0, 0, 0, 0), Want(0, 0, 0, 0);
			for (int32 Index = 0; Index < Count && Pixels.Num() == Count; ++Index)
			{
				const int32 X = Rect.Min.X + Index % Rect.Width(), Y = Rect.Min.Y + Index / Rect.Width();
				const FColor E = Expected(Format, X, Y, Seed + Mip * 17 + Slice * 29);
				if (!Near(Pixels[Index], E, Tolerance))
				{
					if (Bad++ == 0) { FirstBad = Index; Got = Pixels[Index]; Want = E; }
				}
			}
			const bool bPassed = Pixels.Num() == Count && Bad == 0;
			Report(*FString::Printf(TEXT("T29-%s"), *Case), bPassed, FString::Printf(TEXT("%s %dx%d at (%d,%d) mip %d slice %d: texels %d of %d, wrong %d, first wrong %d got %s want %s, texel 0 %s, %.1f ms"),
				GPixelFormats[Format].Name, Rect.Width(), Rect.Height(), Rect.Min.X, Rect.Min.Y, Mip, Slice, Pixels.Num(), Count, Bad, FirstBad,
				*ColorText(Got), *ColorText(Want), Pixels.Num() > 0 ? *ColorText(Pixels[0]) : TEXT("-"), Ms));
		}

		/** ReadSurfaceFloatData of Rect (mip 0, slice 0) against the decoded values within Tolerance */
		void CheckFloat(FRHICommandListImmediate& RHICmdList, const FString& Case, FRHITexture* Texture, EPixelFormat Format, FIntRect Rect, int32 Seed, float Tolerance)
		{
			TArray<FFloat16Color> Pixels;
			RHICmdList.ReadSurfaceFloatData(Texture, Rect, Pixels, CubeFace_PosX, 0, 0);
			const int32 Count = Rect.Width() * Rect.Height();
			int32 Bad = 0;
			FLinearColor First(0, 0, 0, 0), FirstWant(0, 0, 0, 0);
			for (int32 Index = 0; Index < Count && Pixels.Num() == Count; ++Index)
			{
				const int32 X = Rect.Min.X + Index % Rect.Width(), Y = Rect.Min.Y + Index / Rect.Width();
				FLinearColor Want;
				if (Format == PF_BC6H)
				{
					const int32 BX = X / 4, BY = Y / 4;
					auto H = [&](int32 C) { FFloat16 F; F.Encoded = uint16(((E10(BX, BY, Seed, C) * 64 + 32) * 31) >> 6); return F.GetFloat(); };
					Want = FLinearColor(H(0), H(1), H(2), 1.0f);
				}
				else
				{
					// the decoded texel as a shader sees it: BC4 is (R, 0, 0, 1), not the grey of the FColor read
					const FColor E = Expected(Format, X, Y, Seed);
					Want = Format == PF_BC4 ? FLinearColor(E.R / 255.0f, 0.0f, 0.0f, 1.0f) : FLinearColor(E.R / 255.0f, E.G / 255.0f, E.B / 255.0f, E.A / 255.0f);
				}
				const FLinearColor Got(Pixels[Index].R.GetFloat(), Pixels[Index].G.GetFloat(), Pixels[Index].B.GetFloat(), Pixels[Index].A.GetFloat());
				if (!(FMath::Abs(Got.R - Want.R) <= Tolerance && FMath::Abs(Got.G - Want.G) <= Tolerance && FMath::Abs(Got.B - Want.B) <= Tolerance && FMath::Abs(Got.A - Want.A) <= Tolerance))
				{
					if (Bad++ == 0) { First = Got; FirstWant = Want; }
				}
			}
			const bool bPassed = Pixels.Num() == Count && Bad == 0;
			Report(*FString::Printf(TEXT("T29-%s"), *Case), bPassed, FString::Printf(TEXT("%s %dx%d float: texels %d of %d, wrong %d, first wrong got %s want %s"),
				GPixelFormats[Format].Name, Rect.Width(), Rect.Height(), Pixels.Num(), Count, Bad, *First.ToString(), *FirstWant.ToString()));
		}
	}

	void T29BCReadback(FRHICommandListImmediate& RHICmdList)
	{
		using namespace T29;
		const EPixelFormat Formats[] = { PF_DXT1, PF_DXT3, PF_DXT5, PF_BC4, PF_BC5, PF_BC7, PF_BC6H, PF_ASTC_4x4, PF_ASTC_6x6, PF_ASTC_8x8, PF_ASTC_10x10, PF_ASTC_12x12 };
		int32 Tested = 0;
		for (EPixelFormat Format : Formats)
		{
			if (!GPixelFormats[Format].Supported)
			{
				continue;
			}
			++Tested;
			const int32 BW = GPixelFormats[Format].BlockSizeX;
			const int32 Size = BW * 10;   // 40 texels for 4x4 blocks, whole blocks for every ASTC size
			const int32 Tolerance = Format == PF_BC6H ? 1 : 2;   // BC1-3: the 565 expansion and the 1/3 interpolation rounding
			const FString Name = GPixelFormats[Format].Name;
			FTextureRHIRef Texture = Make(RHICmdList, Format, Size, 2, 1, false, 5);
			Check(RHICmdList, Name + TEXT("-full"), Texture, Format, FIntRect(0, 0, Size, Size), 0, 0, 5, Tolerance);
			Check(RHICmdList, Name + TEXT("-unaligned"), Texture, Format, FIntRect(3, 5, Size - 2, Size - 1), 0, 0, 5, Tolerance);
			Check(RHICmdList, Name + TEXT("-mip1"), Texture, Format, FIntRect(0, 0, Size / 2, Size / 2), 1, 0, 5, Tolerance);
			if (Format == PF_DXT1 || Format == PF_BC6H || Format == PF_BC4)
			{
				CheckFloat(RHICmdList, Name + TEXT("-float"), Texture, Format, FIntRect(0, 0, Size, Size), 5, Format == PF_BC6H ? 0.0f : 2.5f / 255.0f);
			}
			if (Format == PF_DXT1 || Format == PF_BC7 || Format == PF_ASTC_4x4)
			{
				FTextureRHIRef Array = Make(RHICmdList, Format, Size, 1, 2, false, 9);
				Check(RHICmdList, Name + TEXT("-slice1"), Array, Format, FIntRect(0, 0, Size, Size), 0, 1, 9, Tolerance);
			}
			if (Format == PF_DXT1 || Format == PF_DXT3 || Format == PF_DXT5 || Format == PF_BC7 || IsASTC(Format))
			{
				FTextureRHIRef Srgb = Make(RHICmdList, Format, Size, 1, 1, true, 11);
				Check(RHICmdList, Name + TEXT("-srgb"), Srgb, Format, FIntRect(0, 0, Size, Size), 0, 0, 11, Tolerance);
			}
		}
		if (GPixelFormats[PF_DXT1].Supported)
		{
			// the bug's read: a whole 1024x1024 PF_DXT1 texture (DMXFixtureComponent's GetTextureCenterColors reads its texture whole).
			// -T29BigSize=<N> (a multiple of 4, up to 8192) reads N x N instead: before the fix a large one read past the end of the
			// wasm memory (the web build's form of the editor's access violation)
			int32 BigSize = 1024;
			FParse::Value(FCommandLine::Get(), TEXT("T29BigSize="), BigSize);
			BigSize = FMath::Clamp(BigSize / 4 * 4, 4, 8192);
			FTextureRHIRef Big = Make(RHICmdList, PF_DXT1, BigSize, 1, 1, false, 7);
			Check(RHICmdList, FString::Printf(TEXT("PF_DXT1-%d"), BigSize), Big, PF_DXT1, FIntRect(0, 0, BigSize, BigSize), 0, 0, 7, 2);
		}
		if (GPixelFormats[PF_DXT1].Supported)
		{
			// a read the RHI cannot decode returns zeros of the rect's size (and a warning line), never reads past an array: a mip the
			// texture lacks, and a 3D texture (where the device takes BC volume textures)
			// (the output arrays already hold texels of the right count: a refused read clears them, it keeps none of an earlier read)
			FTextureRHIRef OneMip = Make(RHICmdList, PF_DXT1, 16, 1, 1, false, 3);
			TArray<FColor> Pixels;
			Pixels.Init(FColor(1, 2, 3, 4), 256);
			FReadSurfaceDataFlags Flags;
			Flags.SetMip(4);
			RHICmdList.ReadSurfaceData(OneMip, FIntRect(0, 0, 16, 16), Pixels, Flags);
			int32 NonZero = 0;
			for (const FColor& C : Pixels) { NonZero += C.DWColor() != 0 ? 1 : 0; }
			Report(TEXT("T29-refused-mip"), Pixels.Num() == 256 && NonZero == 0, FString::Printf(TEXT("mip 4 of a 1-mip DXT1 texture: texels %d of 256, not zero %d"), Pixels.Num(), NonZero));
			if (GWebGPU.bBCSliced3D)
			{
				const FRHITextureCreateDesc Desc3D = FRHITextureCreateDesc::Create3D(TEXT("T29BC3D"), 8, 8, 4, PF_DXT1).SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask);
				FTextureRHIRef Volume = RHICmdList.CreateTexture(Desc3D);
				TArray<FColor> VolumePixels;
				VolumePixels.Init(FColor(1, 2, 3, 4), 64);
				RHICmdList.ReadSurfaceData(Volume, FIntRect(0, 0, 8, 8), VolumePixels, FReadSurfaceDataFlags());
				int32 VolumeNonZero = 0;
				for (const FColor& C : VolumePixels) { VolumeNonZero += C.DWColor() != 0 ? 1 : 0; }
				Report(TEXT("T29-refused-3d"), VolumePixels.Num() == 64 && VolumeNonZero == 0,
					FString::Printf(TEXT("3D DXT1 8x8x4: texels %d of 64, not zero %d"), VolumePixels.Num(), VolumeNonZero));
			}
			// a float read with the flags' defaults (CubeFace_MAX) of a plain 2D texture reads its layer 0: the face is a cube's only
			FTextureRHIRef Plain = Make(RHICmdList, PF_DXT1, 16, 1, 1, false, 5);
			TArray<FFloat16Color> Halves;
			RHICmdList.ReadSurfaceFloatData(Plain, FIntRect(0, 0, 16, 16), Halves, FReadSurfaceDataFlags());
			int32 HalvesSet = 0;
			for (const FFloat16Color& H : Halves) { HalvesSet += (H.R.Encoded | H.G.Encoded | H.B.Encoded) != 0 ? 1 : 0; }
			Report(TEXT("T29-float-default-flags"), Halves.Num() == 256 && HalvesSet > 0,
				FString::Printf(TEXT("ReadSurfaceFloatData of a 2D DXT1 with default flags: texels %d of 256, decoded %d"), Halves.Num(), HalvesSet));
		}
		Report(TEXT("T29-formats"), true, FString::Printf(TEXT("%d block-compressed formats read back (bc %d, astc %d)"), Tested,
			GPixelFormats[PF_DXT1].Supported ? 1 : 0, GPixelFormats[PF_ASTC_4x4].Supported ? 1 : 0));
	}

	// T13 (the GPU Scene test): UE 6.0 makes GPU Scene mandatory. Its two patterns: a compute scatter
	// upload (an upload buffer of (index, value) pairs written into the scene buffer by a compute shader) and an instanced
	// draw whose vertex shader reads per-instance data from a read-only storage buffer by instance index.
	const char* CSScatter = R"WGSL(
struct Update { Index : u32, Pad0 : u32, Pad1 : u32, Pad2 : u32, Offset : vec4f, Color : vec4f };
@group(0) @binding(0) var<storage, read> Updates : array<Update>;
@group(0) @binding(1) var<storage, read_write> Scene : array<vec4f>;
@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) Id : vec3u) {
	if (Id.x < arrayLength(&Updates)) {
		let U = Updates[Id.x];
		Scene[U.Index * 2u] = U.Offset;
		Scene[U.Index * 2u + 1u] = U.Color;
	}
})WGSL";

	const char* VSInstanced = R"WGSL(
@group(0) @binding(0) var<storage, read> Scene : array<vec4f>;
struct Out { @builtin(position) Pos : vec4f, @location(0) Color : vec4f };
@vertex fn main(@location(0) P : vec3f, @builtin(instance_index) Instance : u32) -> Out {
	let Offset = Scene[Instance * 2u];
	var O : Out;
	O.Pos = vec4f(P.xy * Offset.w + Offset.xy, P.z, 1.0);
	O.Color = Scene[Instance * 2u + 1u];
	return O;
})WGSL";

	void T13GPUScene(FRHICommandListImmediate& RHICmdList)
	{
		FComputeShaderRHIRef Scatter = MakeShader<FComputeShaderRHIRef>(EWebGPUShaderStage::Compute, CSScatter, { StorageReadBinding(0, 0, 0), StorageBinding(0, 1, 0) });
		TArray<FWebGPUVertexInput> PositionInput;
		PositionInput.Add({ 0, 0, 3, 0 });
		FVertexShaderRHIRef Instanced = MakeShader<FVertexShaderRHIRef>(EWebGPUShaderStage::Vertex, VSInstanced, { StorageReadBinding(0, 0, 0) }, PositionInput);

		// The scene buffer: 4 instances of (offset, color), filled by the scatter from an upload buffer written in reverse order
		constexpr uint32 Instances = 4;
		const FRHIBufferCreateDesc SceneDesc = FRHIBufferCreateDesc::CreateStructured<FVector4f>(TEXT("T13Scene"), Instances * 2)
			.AddUsage(BUF_UnorderedAccess | BUF_ShaderResource).SetInitialState(ERHIAccess::UAVCompute);
		FBufferRHIRef Scene = RHICmdList.CreateBuffer(SceneDesc);
		struct FUpdate { uint32 Index, Pad[3]; FVector4f Offset; FLinearColor Color; };
		const FLinearColor Colors[4] = { FLinearColor(1, 0, 0, 1), FLinearColor(0, 1, 0, 1), FLinearColor(0, 0, 1, 1), FLinearColor(1, 1, 0, 1) };
		const FVector2f Offsets[4] = { FVector2f(-0.5f, 0.5f), FVector2f(0.5f, 0.5f), FVector2f(-0.5f, -0.5f), FVector2f(0.5f, -0.5f) };
		TArray<FUpdate> Updates;
		for (int32 Index = Instances - 1; Index >= 0; --Index)
		{
			Updates.Add({ uint32(Index), { 0, 0, 0 }, FVector4f(Offsets[Index].X, Offsets[Index].Y, 0, 0.5f), Colors[Index] });
		}
		const FRHIBufferCreateDesc UploadDesc = FRHIBufferCreateDesc::CreateStructured<FUpdate>(TEXT("T13Upload"), Updates.Num())
			.AddUsage(BUF_ShaderResource | BUF_Volatile).SetInitialState(ERHIAccess::SRVCompute);
		FBufferRHIRef Upload = RHICmdList.CreateBuffer(UploadDesc);
		void* Mapped = RHICmdList.LockBuffer(Upload, 0, Updates.Num() * sizeof(FUpdate), RLM_WriteOnly);
		FMemory::Memcpy(Mapped, Updates.GetData(), Updates.Num() * sizeof(FUpdate));
		RHICmdList.UnlockBuffer(Upload);

		FShaderResourceViewRHIRef UploadSRV = RHICmdList.CreateShaderResourceView(Upload, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(Upload));
		FUnorderedAccessViewRHIRef SceneUAV = RHICmdList.CreateUnorderedAccessView(Scene, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Scene));
		SetComputePipelineState(RHICmdList, Scatter.GetReference());
		FRHIBatchedShaderParameters& CSParameters = RHICmdList.GetScratchShaderParameters();
		CSParameters.SetShaderResourceViewParameter(0, UploadSRV);
		CSParameters.SetUAVParameter(0, SceneUAV);
		RHICmdList.SetBatchedShaderParameters(Scatter.GetReference(), CSParameters);
		RHICmdList.DispatchComputeShader(1, 1, 1);
		RHICmdList.Transition(FRHITransitionInfo(Scene, ERHIAccess::UAVCompute, ERHIAccess::SRVGraphics));

		// One instanced draw of the quad, placed and coloured by the vertex shader's storage reads
		const FVector3f Vertices[6] = { FVector3f(-1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, 1, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FShaderResourceViewRHIRef SceneSRV = RHICmdList.CreateShaderResourceView(Scene, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(Scene));
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T13"));
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, TEXT("T13"));
		FGraphicsPipelineStateInitializer Init;
		RHICmdList.ApplyCachedRenderTargets(Init);
		Init.BoundShaderState.VertexDeclarationRHI = GShaders.Float3;
		Init.BoundShaderState.VertexShaderRHI = Instanced;
		Init.BoundShaderState.PixelShaderRHI = GShaders.Color;
		Init.BlendState = TStaticBlendState<>::GetRHI();
		Init.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
		Init.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
		Init.PrimitiveType = PT_TriangleList;
		SetGraphicsPipelineState(RHICmdList, Init, 0);
		FRHIBatchedShaderParameters& VSParameters = RHICmdList.GetScratchShaderParameters();
		VSParameters.SetShaderResourceViewParameter(0, SceneSRV);
		RHICmdList.SetBatchedShaderParameters(Instanced.GetReference(), VSParameters);
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 2, Instances);
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor TL = At(Pixels, 64, 64), TR = At(Pixels, 192, 64), BL = At(Pixels, 64, 192), BR = At(Pixels, 192, 192);
		Report(TEXT("T13-gpuscene"), Near(TL, FColor(255, 0, 0, 255)) && Near(TR, FColor(0, 255, 0, 255)) && Near(BL, FColor(0, 0, 255, 255)) && Near(BR, FColor(255, 255, 0, 255)),
			FString::Printf(TEXT("%s %s %s %s"), *ColorText(TL), *ColorText(TR), *ColorText(BL), *ColorText(BR)));
		SaveImage(TEXT("T13"), Pixels, TestSize, TestSize);
	}

	// T14: a large game's mobile deferred GBuffer without framebuffer fetch: four colour targets in one pass (scene colour
	// FloatRGBA, GBufferA A2B10G10R10, GBufferB and GBufferC RGBA8, C as sRGB), 32 bytes per sample in WebGPU's accounting
	const char* PSGBuffer = R"WGSL(
struct GBuffer { @location(0) SceneColor : vec4f, @location(1) A : vec4f, @location(2) B : vec4f, @location(3) C : vec4f };
@fragment fn main(@location(0) Color : vec4f) -> GBuffer {
	var O : GBuffer;
	O.SceneColor = vec4f(2.0, 0.5, 0.25, 1.0);
	O.A = vec4f(0.5, 0.5, 1.0, 0.0);
	O.B = vec4f(0.0, 1.0, 0.0, 1.0);
	O.C = Color;
	return O;
})WGSL";

	void T14GBuffer(FRHICommandListImmediate& RHICmdList)
	{
		FPixelShaderRHIRef GBufferPS = MakeShader<FPixelShaderRHIRef>(EWebGPUShaderStage::Pixel, PSGBuffer);
		FTextureRHIRef SceneColor = MakeTarget(RHICmdList, TEXT("T14SceneColor"), PF_FloatRGBA);
		FTextureRHIRef GBufferA = MakeTarget(RHICmdList, TEXT("T14GBufferA"), PF_A2B10G10R10);
		FTextureRHIRef GBufferB = MakeTarget(RHICmdList, TEXT("T14GBufferB"), PF_R8G8B8A8);
		const FRHITextureCreateDesc CDesc = FRHITextureCreateDesc::Create2D(TEXT("T14GBufferC"), TestSize, TestSize, PF_R8G8B8A8)
			.SetFlags(ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::ShaderResource | ETextureCreateFlags::SRGB)
			.SetClearValue(FClearValueBinding(FLinearColor::Black)).SetInitialState(ERHIAccess::RTV);
		FTextureRHIRef GBufferC = RHICmdList.CreateTexture(CDesc);
		FRHITexture* Targets[4] = { SceneColor, GBufferA, GBufferB, GBufferC };
		FRHIRenderPassInfo Pass(4, Targets, ERenderTargetActions::Clear_Store);
		const FVector3f Vertices[6] = { FVector3f(-1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(1, 1, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		RHICmdList.BeginRenderPass(Pass, TEXT("T14"));
		FGraphicsPipelineStateInitializer Init;
		RHICmdList.ApplyCachedRenderTargets(Init);
		Init.BoundShaderState.VertexDeclarationRHI = GShaders.Float3;
		Init.BoundShaderState.VertexShaderRHI = GShaders.Positions;
		Init.BoundShaderState.PixelShaderRHI = GBufferPS;
		Init.BlendState = TStaticBlendState<>::GetRHI();
		Init.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
		Init.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
		Init.PrimitiveType = PT_TriangleList;
		SetGraphicsPipelineState(RHICmdList, Init, 0);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 0, 1, 1));
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderPass();
		const TArray<FColor> B = Read(RHICmdList, GBufferB);
		const TArray<FColor> C = Read(RHICmdList, GBufferC);
		const FColor BC = At(B, 128, 128), CC = At(C, 128, 128);
		Report(TEXT("T14-gbuffer-mrt"), Near(BC, FColor(0, 255, 0, 255)) && Near(CC, FColor(255, 0, 255, 255)),
			FString::Printf(TEXT("GBufferB %s GBufferC %s"), *ColorText(BC), *ColorText(CC)));
	}

	void PresentTriangle(FRHICommandListImmediate& RHICmdList)
	{
#if PLATFORM_WASM
		FViewportRHIRef Viewport = RHICreateViewport(nullptr, 512, 512, false, PF_B8G8R8A8);
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			RHICmdList.BeginDrawingViewport(Viewport, nullptr);
			FTextureRHIRef BackBuffer = RHIGetViewportBackBuffer(Viewport);
			DrawTriangle(RHICmdList, BackBuffer);
			RHICmdList.EndDrawingViewport(Viewport, true, false);
		}
		FPlatformMisc::LocalPrint(TEXT("HARNESS SHOT canvas-triangle"));
		FPlatformProcess::Sleep(1.0f);
#endif
	}

	/**
	 * T26 (-GPUFrameTimeTest[=<frames>], with -WebGPUGPUTime; not in the default set; default 240 frames): the GPU frame time
	 * the RHI publishes from pass timestamps (UE::WebGPU::LastGPUFrameMs, stat unit's GPU and dynamic resolution's input) is a
	 * plausible GPU time. Presents the frames into a 512x512 viewport (the page's canvas), each with three timed render passes
	 * (two into an offscreen target, one into the back buffer), and reads the published value after each present. Over the
	 * second half of the frames: a value was published in at least a quarter of them, their median is at most 1.5 times the
	 * median wall time per frame plus 2 ms (the GPU cannot be busier than the frames are long) and their maximum at most 10
	 * times it plus 20 ms. With -WebGPUTestStuckBeginTimestamp (UE-413256: the begin-of-pass timestamp keeps one value) a value
	 * timed from that begin reads the time since it, seconds and growing, and fails both bounds
	 */
	void T26GPUFrameTime(FRHICommandListImmediate& RHICmdList, int32 Frames)
	{
#if PLATFORM_WASM
		if (!UE::WebGPU::GPUFrameTimeRequested())
		{
			Report(TEXT("T26-gpu-frame-time"), false, TEXT("needs -WebGPUGPUTime"));
			return;
		}
		FViewportRHIRef Viewport = RHICreateViewport(nullptr, 512, 512, false, PF_B8G8R8A8);
		FTextureRHIRef Offscreen = MakeTarget(RHICmdList, TEXT("T26"), PF_R8G8B8A8, FLinearColor(0, 0, 0, 1));
		TArray<double> GpuMs, WallMs;
		double Previous = FPlatformTime::Seconds();
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			RHICmdList.BeginDrawingViewport(Viewport, nullptr);
			DrawTriangle(RHICmdList, Offscreen);
			DrawTriangle(RHICmdList, Offscreen, ERenderTargetActions::Load_Store);
			DrawTriangle(RHICmdList, RHIGetViewportBackBuffer(Viewport));
			RHICmdList.EndDrawingViewport(Viewport, true, false);
			const double Now = FPlatformTime::Seconds();
			const double Published = UE::WebGPU::LastGPUFrameMs();
			if (Frame >= Frames / 2)
			{
				WallMs.Add((Now - Previous) * 1000.0);
				if (Published >= 0.0)
				{
					GpuMs.Add(Published);
				}
			}
			Previous = Now;
		}
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		auto Median = [](TArray<double> Values) { Values.Sort(); return Values.Num() ? Values[Values.Num() / 2] : 0.0; };
		const double WallMedian = Median(WallMs), GpuMedian = Median(GpuMs);
		double GpuMax = 0.0;
		for (double Ms : GpuMs) { GpuMax = FMath::Max(GpuMax, Ms); }
		const bool bPublished = GpuMs.Num() > 0 && GpuMs.Num() * 4 >= WallMs.Num();
		const bool bPassed = bPublished && GpuMedian <= WallMedian * 1.5 + 2.0 && GpuMax <= WallMedian * 10.0 + 20.0;
		Report(TEXT("T26-gpu-frame-time"), bPassed, FString::Printf(TEXT("published %d of %d frames, gpu_ms median %.3f max %.3f, wall ms per frame median %.3f"),
			GpuMs.Num(), WallMs.Num(), GpuMedian, GpuMax, WallMedian));
#endif
	}

	/** A texture of Format (1 or 4 bytes per texel), Width x Height, texel bytes (X * 7 + Y * 13 + Channel * 51) & 255 */
	FTextureRHIRef T16MakeTexture(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, EPixelFormat Format, uint32 Width, uint32 Height, ETextureCreateFlags Flags)
	{
		const uint32 BlockBytes = GPixelFormats[Format].BlockBytes;
		const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(Name, Width, Height, Format)
			.SetFlags(Flags).SetInitialState(ERHIAccess::CopyDest);
		FTextureRHIRef Texture = RHICmdList.CreateTexture(Desc);
		if (EnumHasAnyFlags(Flags, ETextureCreateFlags::ShaderResource))
		{
			TArray<uint8> Bytes;
			Bytes.SetNumUninitialized(Width * Height * BlockBytes);
			for (uint32 Y = 0; Y < Height; ++Y)
			{
				for (uint32 X = 0; X < Width * BlockBytes; ++X)
				{
					Bytes[Y * Width * BlockBytes + X] = uint8(((X / BlockBytes) * 7 + Y * 13 + (X % BlockBytes) * 51) & 255);
				}
			}
			RHICmdList.UpdateTexture2D(Texture, 0, FUpdateTextureRegion2D(0, 0, 0, 0, Width, Height), Width * BlockBytes, Bytes.GetData());
		}
		return Texture;
	}

	/**
	 * Readbacks with their content checked against known bytes, through each way the RHI reads a mapped copy:
	 * a staging buffer copied from a 16-byte offset (read whole into the staging buffer's memory), a read-only lock at an
	 * offset that is not 4-byte aligned (the lock hands out bytes inside its aligned read), ReadSurfaceData of a 1101-texel
	 * wide RGBA8 texture (4404-byte rows of a 4608-byte pitch, read row by row), of an A8 one (stored as RGBA8: converted
	 * through the chunked path) and of a G8 one (1101-byte rows, not a multiple of 4: copied through the chunked path), and the
	 * same three textures copied into CPU-readback textures and mapped (the copy's callback); and a non-zero UAV clear of a
	 * 1101-texel RGBA8 texture read back (the pattern buffer filled in one run)
	 */
	void T16Readbacks(FRHICommandListImmediate& RHICmdList)
	{
		constexpr uint32 Count = 64;
		TResourceArray<uint32> Words;
		Words.SetNumUninitialized(Count);
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			Words[Index] = 0x01000193u * (Index + 1) ^ 0x5A5A5A5Au;
		}
		const TArray<uint8> Known(reinterpret_cast<const uint8*>(Words.GetData()), Count * 4);
		const FRHIBufferCreateDesc BufferDesc = FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T16Buffer"), Count)
			.AddUsage(BUF_ShaderResource).SetInitialState(ERHIAccess::SRVCompute).SetInitActionResourceArray(&Words);
		FBufferRHIRef Buffer = RHICmdList.CreateBuffer(BufferDesc);

		// staging buffer: bytes 16 to 144 of the buffer
		FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
		RHICmdList.CopyToStagingBuffer(Buffer, Staging, 16, 128);
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		const uint8* Staged = static_cast<const uint8*>(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, 128));
		const bool bStaging = Staged && FMemory::Memcmp(Staged, Known.GetData() + 16, 128) == 0;
		RHICmdList.UnlockStagingBuffer(Staging);

		// read-only lock: bytes 6 to 27
		const uint8* Locked = static_cast<const uint8*>(RHICmdList.LockBuffer(Buffer, 6, 21, RLM_ReadOnly));
		const bool bLock = Locked && FMemory::Memcmp(Locked, Known.GetData() + 6, 21) == 0;
		RHICmdList.UnlockBuffer(Buffer);

		constexpr uint32 Width = 1101, Height = 6;
		auto Expected = [](uint32 X, uint32 Y, uint32 Channel) { return uint8((X * 7 + Y * 13 + Channel * 51) & 255); };
		uint32 SurfaceBad[3] = { 0, 0, 0 }, MappedBad[3] = { 0, 0, 0 };
		const EPixelFormat Formats[3] = { PF_R8G8B8A8, PF_A8, PF_G8 };
		for (int32 Which = 0; Which < 3; ++Which)
		{
			const EPixelFormat Format = Formats[Which];
			const uint32 BlockBytes = GPixelFormats[Format].BlockBytes;
			FTextureRHIRef Source = T16MakeTexture(RHICmdList, TEXT("T16Source"), Format, Width, Height, ETextureCreateFlags::ShaderResource);
			TArray<FColor> Pixels;
			RHICmdList.ReadSurfaceData(Source, FIntRect(0, 0, Width, Height), Pixels, FReadSurfaceDataFlags());
			for (uint32 Y = 0; Y < Height; ++Y)
			{
				for (uint32 X = 0; X < Width; ++X)
				{
					const FColor Got = Pixels.IsValidIndex(Y * Width + X) ? Pixels[Y * Width + X] : FColor(1, 2, 3, 4);
					// RGBA8 reads back as its four channels; a 1-byte format as gray with alpha 255
					const FColor Want = BlockBytes == 4 ? FColor(Expected(X, Y, 0), Expected(X, Y, 1), Expected(X, Y, 2), Expected(X, Y, 3))
						: FColor(Expected(X, Y, 0), Expected(X, Y, 0), Expected(X, Y, 0), 255);
					SurfaceBad[Which] += Got != Want ? 1 : 0;
				}
			}
			FTextureRHIRef Readback = T16MakeTexture(RHICmdList, TEXT("T16Readback"), Format, Width, Height, ETextureCreateFlags::CPUReadback);
			FRHICopyTextureInfo Copy;
			Copy.Size = FIntVector(Width, Height, 1);
			RHICmdList.CopyTexture(Source, Readback, Copy);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			void* Data = nullptr;
			int32 MappedWidth = 0, MappedHeight = 0;
			RHICmdList.MapStagingSurface(Readback, Data, MappedWidth, MappedHeight);
			const uint8* Bytes = static_cast<const uint8*>(Data);
			for (uint32 Y = 0; Y < Height; ++Y)
			{
				for (uint32 X = 0; X < Width * BlockBytes; ++X)
				{
					MappedBad[Which] += !Bytes || Bytes[Y * Width * BlockBytes + X] != Expected(X / BlockBytes, Y, X % BlockBytes) ? 1 : 0;
				}
			}
			RHICmdList.UnmapStagingSurface(Readback);
		}
		// a non-zero UAV clear of the same width (its rows are written from the pattern image in one run, padding included)
		uint32 ClearBad = 0;
		{
			const FRHITextureCreateDesc ClearDesc = FRHITextureCreateDesc::Create2D(TEXT("T16Clear"), Width, Height, PF_R8G8B8A8)
				.SetFlags(ETextureCreateFlags::UAV | ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::UAVCompute);
			FTextureRHIRef Cleared = RHICmdList.CreateTexture(ClearDesc);
			FUnorderedAccessViewRHIRef UAV = RHICmdList.CreateUnorderedAccessView(Cleared, FRHIViewDesc::CreateTextureUAV().SetDimensionFromTexture(Cleared));
			RHICmdList.ClearUAVFloat(UAV, FVector4f(0.2f, 0.4f, 0.6f, 0.8f));
			RHICmdList.Transition(FRHITransitionInfo(Cleared, ERHIAccess::UAVCompute, ERHIAccess::CopySrc));
			TArray<FColor> Pixels;
			RHICmdList.ReadSurfaceData(Cleared, FIntRect(0, 0, Width, Height), Pixels, FReadSurfaceDataFlags());
			for (uint32 At = 0; At < Width * Height; ++At)
			{
				ClearBad += !Pixels.IsValidIndex(int32(At)) || !Near(Pixels[At], FColor(51, 102, 153, 204), 1) ? 1 : 0;
			}
		}
		Report(TEXT("T16-readbacks"), bStaging && bLock && SurfaceBad[0] == 0 && SurfaceBad[1] == 0 && SurfaceBad[2] == 0 && MappedBad[0] == 0
			&& MappedBad[1] == 0 && MappedBad[2] == 0 && ClearBad == 0,
			FString::Printf(TEXT("staging_at_16=%d lock_at_6=%d surface_rgba8_bad=%u surface_a8_bad=%u surface_g8_bad=%u mapped_rgba8_bad=%u mapped_a8_bad=%u mapped_g8_bad=%u clear_rgba8_bad=%u"),
				bStaging, bLock, SurfaceBad[0], SurfaceBad[1], SurfaceBad[2], MappedBad[0], MappedBad[1], MappedBad[2], ClearBad));
	}

	// ------------------------------------------------------------------------------------------------------------------
	// T19: typed views of an 8- or 16-bit format bind an expanded copy (one 32-bit word per element) next to the buffer's
	// packed bytes. Each leg clears a buffer through a 32-bit view and writes it through a narrow one, then reads the packed
	// bytes back (staging copy): the clear and the narrow writes on either side of it must all survive. Natively and on the web.

	/** A compute shader that writes Value to the elements First to First + Count of its storage binding (a typed UAV) */
	FComputeShaderRHIRef T19WriteShader(uint32 First, uint32 Count, uint32 Value)
	{
		const FAnsiString Wgsl = FAnsiString::Printf(R"WGSL(
@group(0) @binding(0) var<storage, read_write> Data : array<u32>;
@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) Id : vec3u) {
	if (Id.x < %uu) { Data[Id.x + %uu] = %uu; }
})WGSL", Count, First, Value);
		return MakeShader<FComputeShaderRHIRef>(EWebGPUShaderStage::Compute, *Wgsl, { StorageBinding(0, 0, 0) });
	}

	/** A pixel shader that writes Value to the element (x mod Count) of its storage binding (a typed UAV), for every pixel */
	FPixelShaderRHIRef T19PixelWriteShader(uint32 Count, uint32 Value)
	{
		const FAnsiString Wgsl = FAnsiString::Printf(R"WGSL(
@group(1) @binding(0) var<storage, read_write> Data : array<u32>;
@fragment fn main(@builtin(position) Pos : vec4f) -> @location(0) vec4f {
	Data[u32(Pos.x) %% %uu] = %uu;
	return vec4f(0.0, 0.0, 0.0, 1.0);
})WGSL", Count, Value);
		return MakeShader<FPixelShaderRHIRef>(EWebGPUShaderStage::Pixel, *Wgsl, { StorageBinding(1, 0, 0) });
	}

	const char* CST19CopyOut = R"WGSL(
@group(0) @binding(0) var<storage, read> Source : array<u32>;
@group(0) @binding(1) var<storage, read_write> Out : array<u32>;
@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) Id : vec3u) {
	if (Id.x < arrayLength(&Out) && Id.x < arrayLength(&Source)) { Out[Id.x] = Source[Id.x]; }
})WGSL";

	void T19Dispatch(FRHICommandListImmediate& RHICmdList, FRHIComputeShader* Shader, FRHIUnorderedAccessView* UAV, uint32 Threads)
	{
		SetComputePipelineState(RHICmdList, Shader);
		FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
		Parameters.SetUAVParameter(0, UAV);
		RHICmdList.SetBatchedShaderParameters(Shader, Parameters);
		RHICmdList.DispatchComputeShader(FMath::DivideAndRoundUp(Threads, 64u), 1, 1);
	}

	/** A full-target draw whose pixel shader writes the UAV */
	void T19Draw(FRHICommandListImmediate& RHICmdList, FRHIPixelShader* Shader, FRHIUnorderedAccessView* UAV)
	{
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T19"));
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, TEXT("T19"));
		FGraphicsPipelineStateInitializer Init;
		RHICmdList.ApplyCachedRenderTargets(Init);
		Init.BoundShaderState.VertexDeclarationRHI = PipelineStateCache::GetOrCreateVertexDeclaration(FVertexDeclarationElementList());
		Init.BoundShaderState.VertexShaderRHI = GShaders.Quad;
		Init.BoundShaderState.PixelShaderRHI = Shader;
		Init.BlendState = TStaticBlendState<>::GetRHI();
		Init.RasterizerState = TStaticRasterizerState<>::GetRHI();
		Init.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
		Init.PrimitiveType = PT_TriangleList;
		SetGraphicsPipelineState(RHICmdList, Init, 0);
		FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
		Parameters.SetUAVParameter(0, UAV);
		RHICmdList.SetBatchedShaderParameters(Shader, Parameters);
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderPass();
	}

	/** The packed bytes of a buffer, through a staging copy */
	TArray<uint8> T19Packed(FRHICommandListImmediate& RHICmdList, FRHIBuffer* Buffer, uint32 Bytes)
	{
		FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
		RHICmdList.CopyToStagingBuffer(Buffer, Staging, 0, Bytes);
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		TArray<uint8> Out;
		Out.SetNumZeroed(Bytes);
		if (const uint8* Staged = static_cast<const uint8*>(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, Bytes)))
		{
			FMemory::Memcpy(Out.GetData(), Staged, Bytes);
		}
		RHICmdList.UnlockStagingBuffer(Staging);
		return Out;
	}

	/** Elements of a narrow typed SRV, each widened to a 32-bit word by a compute shader that reads the view (not the packed bytes) */
	TArray<uint32> T19ViewValues(FRHICommandListImmediate& RHICmdList, FRHIShaderResourceView* SRV, uint32 Elements)
	{
		static FComputeShaderRHIRef CopyOut;
		if (!CopyOut)
		{
			CopyOut = MakeShader<FComputeShaderRHIRef>(EWebGPUShaderStage::Compute, CST19CopyOut, { StorageReadBinding(0, 0, 0), StorageBinding(0, 1, 0) });
		}
		FBufferRHIRef Out = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T19Out"), Elements)
			.AddUsage(BUF_UnorderedAccess | BUF_ShaderResource).SetInitialState(ERHIAccess::UAVCompute));
		FUnorderedAccessViewRHIRef OutUAV = RHICmdList.CreateUnorderedAccessView(Out, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Out));
		SetComputePipelineState(RHICmdList, CopyOut.GetReference());
		FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
		Parameters.SetShaderResourceViewParameter(0, SRV);
		Parameters.SetUAVParameter(0, OutUAV);
		RHICmdList.SetBatchedShaderParameters(CopyOut.GetReference(), Parameters);
		RHICmdList.DispatchComputeShader(FMath::DivideAndRoundUp(Elements, 64u), 1, 1);
		const TArray<uint8> Bytes = T19Packed(RHICmdList, Out, Elements * 4);
		TArray<uint32> Values;
		Values.SetNumZeroed(Elements);
		FMemory::Memcpy(Values.GetData(), Bytes.GetData(), Elements * 4);
		return Values;
	}

	FBufferRHIRef T19Buffer(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, uint32 Bytes)
	{
		return RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateVertex(Name, Bytes)
			.AddUsage(BUF_ShaderResource | BUF_UnorderedAccess).SetInitialState(ERHIAccess::UAVCompute));
	}

	FUnorderedAccessViewRHIRef T19TypedUAV(FRHICommandListImmediate& RHICmdList, FRHIBuffer* Buffer, EPixelFormat Format)
	{
		return RHICmdList.CreateUnorderedAccessView(Buffer, FRHIViewDesc::CreateBufferUAV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(Format));
	}

	FShaderResourceViewRHIRef T19TypedSRV(FRHICommandListImmediate& RHICmdList, FRHIBuffer* Buffer, EPixelFormat Format)
	{
		return RHICmdList.CreateShaderResourceView(Buffer, FRHIViewDesc::CreateBufferSRV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(Format));
	}

	/** The first index in [First, End) whose byte is not Expected, or -1 */
	int32 T19FirstBad(const TArray<uint8>& Bytes, int32 First, int32 End, uint8 Expected)
	{
		for (int32 Index = First; Index < End; ++Index)
		{
			if (Bytes[Index] != Expected)
			{
				return Index;
			}
		}
		return -1;
	}

	/**
	 * T27 (UE-413118): a CPU buffer upload (a write lock of a vertex buffer) recorded between two draws of one render pass. The
	 * pass is a 4x MSAA colour target that resolves and discards its samples (Clear_DontStore with a resolve target, as the
	 * mobile renderer's MSAA scene colour), with an occlusion query open around the upload and the second draw. Draw 1 fills
	 * the left half from the buffer's old vertices; the lock then rewrites them to the right half, which draw 2 fills. Every
	 * draw must land in the one pass: the left half holds draw 1's colour (a pass ended at the upload discarded those samples
	 * and the next segment's resolve wrote zeros over them), the right half draw 2's, and the query counts draw 2's samples
	 * (a query ended with the first segment read 0). Draw 1 must still read the old vertices (an upload moved before the pass
	 * in place would have moved draw 1 to the right half too). Each arm has its own pass name: the RHI remembers a pass that it
	 * split once and stores its samples from then on, so only a pass's first instance shows the loss.
	 */
	void T27UploadInPassArm(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, bool bDynamic)
	{
		const FVector3f Left[6] = { FVector3f(-1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(0, -1, 0.5f), FVector3f(0, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(0, 1, 0.5f) };
		const FVector3f Right[6] = { FVector3f(0, -1, 0.5f), FVector3f(0, 1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(0, 1, 0.5f), FVector3f(1, 1, 0.5f) };
		// static: the whole buffer is rewritten; dynamic: a buffer twice the size, its first half rewritten (a pooled buffer
		// locked for the bytes a frame needs)
		const uint32 Bytes = sizeof(Left);
		FBufferRHIRef VB;
		if (bDynamic)
		{
			VB = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateVertex(Name, Bytes * 2).AddUsage(BUF_Dynamic).SetInitialState(ERHIAccess::VertexOrIndexBuffer));
			void* Init = RHICmdList.LockBuffer(VB, 0, Bytes, RLM_WriteOnly);
			FMemory::Memcpy(Init, Left, Bytes);
			RHICmdList.UnlockBuffer(VB);
		}
		else
		{
			VB = MakeVertices(RHICmdList, Left);
		}
		FTextureRHIRef Msaa = MakeTarget(RHICmdList, *FString::Printf(TEXT("%sMsaa"), Name), PF_R8G8B8A8, FLinearColor::Black, 4);
		const FRHITextureCreateDesc ResolveDesc = FRHITextureCreateDesc::Create2D(*FString::Printf(TEXT("%sResolve"), Name), TestSize, TestSize, PF_R8G8B8A8)
			.SetFlags(ETextureCreateFlags::ResolveTargetable | ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::ResolveDst);
		FTextureRHIRef Resolve = RHICmdList.CreateTexture(ResolveDesc);
		// made before the pass: the pass's occlusion query set is chosen when it begins
		FRenderQueryRHIRef Query = RHICreateRenderQuery(RQT_Occlusion);
		RHICmdList.SubmitAndBlockUntilGPUIdle();   // the buffer's first contents and the targets exist before the pass

		FRHIRenderPassInfo Pass(Msaa, ERenderTargetActions::Clear_DontStore, Resolve);
		RHICmdList.BeginRenderPass(Pass, Name);
		SetColorPipeline(RHICmdList, Msaa);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 0, 0, 1));
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.BeginRenderQuery(Query);
		void* Mapped = RHICmdList.LockBuffer(VB, 0, Bytes, RLM_WriteOnly);
		FMemory::Memcpy(Mapped, Right, Bytes);
		RHICmdList.UnlockBuffer(VB);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(0, 1, 0, 1));
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderQuery(Query);
		RHICmdList.EndRenderPass();

		const TArray<FColor> Pixels = Read(RHICmdList, Resolve);
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		// occlusion results never block: poll until the readback arrives
		uint64 Samples = 0;
		bool bResult = false;
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while (!(bResult = RHIGetRenderQueryResult(Query, Samples, false)) && FPlatformTime::Seconds() < Deadline)
		{
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			FPlatformProcess::SleepNoStats(0.005f);
		}
		const FColor LeftColor = At(Pixels, 64, 128), RightColor = At(Pixels, 192, 128);
		const bool bLeft = Near(LeftColor, FColor(255, 0, 0, 255)), bRight = Near(RightColor, FColor(0, 255, 0, 255));
		Report(*FString::Printf(TEXT("%s-left-draw1"), Name), bLeft, FString::Printf(TEXT("left %s (draw 1's red expected)"), *ColorText(LeftColor)));
		Report(*FString::Printf(TEXT("%s-right-draw2"), Name), bRight, FString::Printf(TEXT("right %s (draw 2's green expected)"), *ColorText(RightColor)));
		Report(*FString::Printf(TEXT("%s-occlusion"), Name), bResult && Samples > 0, FString::Printf(TEXT("query result %s samples %llu (draw 2 is visible: non-zero expected)"),
			bResult ? TEXT("ready") : TEXT("not ready"), (unsigned long long)Samples));
		SaveImage(Name, Pixels, TestSize, TestSize);
	}

	/**
	 * T27 (UE-413118), the upload before the pass's first draw: an RHI render pass whose WebGPU pass has not begun yet (a pass
	 * without a resolve begins at its first draw) while the submission's encoder is open (a pass into another target came
	 * first). The upload rewrites part of a static buffer (only the first 6 of its 12 vertices) and must reach the draw that
	 * follows: the left half holds the clear, the right half the draw.
	 */
	void T24UploadBeforeFirstDraw(FRHICommandListImmediate& RHICmdList)
	{
		const TCHAR* Name = TEXT("T27-upload-before-first-draw");
		const FVector3f Initial[12] = {
			FVector3f(-1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(0, -1, 0.5f), FVector3f(0, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(0, 1, 0.5f),
			FVector3f(-1, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(0, -1, 0.5f), FVector3f(0, -1, 0.5f), FVector3f(-1, 1, 0.5f), FVector3f(0, 1, 0.5f) };
		const FVector3f Right[6] = { FVector3f(0, -1, 0.5f), FVector3f(0, 1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(1, -1, 0.5f), FVector3f(0, 1, 0.5f), FVector3f(1, 1, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Initial);
		FTextureRHIRef Scratch = MakeTarget(RHICmdList, TEXT("T24Scratch"));
		FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T24FirstDraw"));
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		DrawTriangle(RHICmdList, Scratch);   // opens the submission's encoder
		FRHIRenderPassInfo Pass(Target, ERenderTargetActions::Clear_Store);
		RHICmdList.BeginRenderPass(Pass, Name);
		void* Mapped = RHICmdList.LockBuffer(VB, 0, sizeof(Right), RLM_WriteOnly);
		FMemory::Memcpy(Mapped, Right, sizeof(Right));
		RHICmdList.UnlockBuffer(VB);
		SetColorPipeline(RHICmdList, Target);
		SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(0, 0, 1, 1));
		RHICmdList.SetStreamSource(0, VB, 0);
		RHICmdList.DrawPrimitive(0, 2, 1);
		RHICmdList.EndRenderPass();
		const TArray<FColor> Pixels = Read(RHICmdList, Target);
		const FColor LeftColor = At(Pixels, 64, 128), RightColor = At(Pixels, 192, 128);
		Report(Name, Near(LeftColor, FColor(0, 0, 0, 255)) && Near(RightColor, FColor(0, 0, 255, 255)),
			FString::Printf(TEXT("left %s (the clear) right %s (the draw of the uploaded vertices, blue)"), *ColorText(LeftColor), *ColorText(RightColor)));
	}

	void T27UploadInPass(FRHICommandListImmediate& RHICmdList)
	{
		T27UploadInPassArm(RHICmdList, TEXT("T27-upload-in-msaa-pass-static"), false);
		T27UploadInPassArm(RHICmdList, TEXT("T27-upload-in-msaa-pass-dynamic"), true);
		T24UploadBeforeFirstDraw(RHICmdList);
	}

	void T19TwinCoherence(FRHICommandListImmediate& RHICmdList)
	{
		constexpr uint32 Bytes = 256;
		FString Detail;
		bool bAll = true;
		auto Leg = [&Detail, &bAll](const TCHAR* Name, bool bOk, const FString& What)
		{
			Detail += FString::Printf(TEXT(" %s=%s(%s)"), Name, bOk ? TEXT("ok") : TEXT("bad"), *What);
			bAll &= bOk;
		};

		// clear: an R8 mask whose twin exists (an earlier frame's narrow write) cleared through an R32G32B32A32 view, then half of
		// it written through its R8 view, twice on the same buffer (the instance-culling occlusion mask's sequence after its first
		// frame): the other half keeps the clear
		{
			FBufferRHIRef Mask = T19Buffer(RHICmdList, TEXT("T19Clear"), Bytes);
			FUnorderedAccessViewRHIRef Narrow = T19TypedUAV(RHICmdList, Mask, PF_R8_UINT);
			FUnorderedAccessViewRHIRef Wide = T19TypedUAV(RHICmdList, Mask, PF_R32G32B32A32_UINT);
			T19Dispatch(RHICmdList, T19WriteShader(0, Bytes, 1).GetReference(), Narrow, Bytes);   // the earlier frame: the twin exists
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			RHICmdList.ClearUAVUint(Wide, FUintVector4(0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu));
			T19Dispatch(RHICmdList, T19WriteShader(0, Bytes / 2, 5).GetReference(), Narrow, Bytes / 2);
			const TArray<uint8> First = T19Packed(RHICmdList, Mask, Bytes);
			RHICmdList.ClearUAVUint(Wide, FUintVector4(0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu));
			T19Dispatch(RHICmdList, T19WriteShader(Bytes / 2, Bytes / 2, 6).GetReference(), Narrow, Bytes / 2);
			const TArray<uint8> Second = T19Packed(RHICmdList, Mask, Bytes);
			const int32 Bad[4] = { T19FirstBad(First, 0, Bytes / 2, 5), T19FirstBad(First, Bytes / 2, Bytes, 0xFF),
				T19FirstBad(Second, 0, Bytes / 2, 0xFF), T19FirstBad(Second, Bytes / 2, Bytes, 6) };
			Leg(TEXT("clear"), Bad[0] < 0 && Bad[1] < 0 && Bad[2] < 0 && Bad[3] < 0, FString::Printf(TEXT("first %02x %02x second %02x %02x"),
				First[0], First[Bytes - 1], Second[0], Second[Bytes - 1]));
		}

		// drawclear: the occlusion mask's frame order: narrow writes in a draw, then a 32-bit clear, then narrow writes of half the
		// elements in a dispatch, with the packed bytes read after each step
		{
			FBufferRHIRef Mask = T19Buffer(RHICmdList, TEXT("T19DrawClear"), Bytes);
			FUnorderedAccessViewRHIRef Narrow = T19TypedUAV(RHICmdList, Mask, PF_R8_UINT);
			FUnorderedAccessViewRHIRef Wide = T19TypedUAV(RHICmdList, Mask, PF_R32G32B32A32_UINT);
			T19Draw(RHICmdList, T19PixelWriteShader(Bytes, 4).GetReference(), Narrow);
			const TArray<uint8> Drawn = T19Packed(RHICmdList, Mask, Bytes);
			RHICmdList.ClearUAVUint(Wide, FUintVector4(0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu));
			const TArray<uint8> Cleared = T19Packed(RHICmdList, Mask, Bytes);
			T19Dispatch(RHICmdList, T19WriteShader(0, Bytes / 2, 5).GetReference(), Narrow, Bytes / 2);
			const TArray<uint8> Written = T19Packed(RHICmdList, Mask, Bytes);
			const int32 Bad[4] = { T19FirstBad(Drawn, 0, Bytes, 4), T19FirstBad(Cleared, 0, Bytes, 0xFF),
				T19FirstBad(Written, 0, Bytes / 2, 5), T19FirstBad(Written, Bytes / 2, Bytes, 0xFF) };
			Leg(TEXT("drawclear"), Bad[0] < 0 && Bad[1] < 0 && Bad[2] < 0 && Bad[3] < 0, FString::Printf(TEXT("drawn %02x cleared %02x written %02x %02x"),
				Drawn[0], Cleared[0], Written[0], Written[Bytes - 1]));
		}

		// partialclear: every element written through the narrow view, then narrow writes of the first half in a draw that nothing
		// reads back (they wait to be packed), then a zero clear of the second half through a 32-bit view, then narrow writes of a
		// few cleared elements in a dispatch, then one readback: the first half keeps the draw's value and the cleared half reads 0
		// except where the dispatch wrote
		{
			constexpr uint32 Written = 8, Size = 512;   // the cleared half starts at 256 bytes, the view offset alignment
			FBufferRHIRef Mask = T19Buffer(RHICmdList, TEXT("T19PartialClear"), Size);
			FUnorderedAccessViewRHIRef Narrow = T19TypedUAV(RHICmdList, Mask, PF_R8_UINT);
			FUnorderedAccessViewRHIRef SecondHalf = RHICmdList.CreateUnorderedAccessView(Mask, FRHIViewDesc::CreateBufferUAV()
				.SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_R32G32B32A32_UINT).SetOffsetInBytes(Size / 2).SetNumElements(Size / 32));
			T19Dispatch(RHICmdList, T19WriteShader(0, Size, 7).GetReference(), Narrow, Size);   // every element 7, packed
			T19Draw(RHICmdList, T19PixelWriteShader(Size, 4).GetReference(), Narrow);   // the first half (the target is 256 wide)
			RHICmdList.ClearUAVUint(SecondHalf, FUintVector4(0u, 0u, 0u, 0u));
			T19Dispatch(RHICmdList, T19WriteShader(Size / 2, Written, 9).GetReference(), Narrow, Written);
			const TArray<uint8> Packed = T19Packed(RHICmdList, Mask, Size);
			const int32 Bad[3] = { T19FirstBad(Packed, 0, Size / 2, 4), T19FirstBad(Packed, Size / 2, Size / 2 + Written, 9),
				T19FirstBad(Packed, Size / 2 + Written, Size, 0) };
			Leg(TEXT("partialclear"), Bad[0] < 0 && Bad[1] < 0 && Bad[2] < 0, FString::Printf(TEXT("first %02x written %02x cleared %02x"),
				Packed[0], Packed[Size / 2], Packed[Size - 1]));
		}

		// skipclear: one target, pipeline and set of bindings for two draws with a 32-bit clear between them; the second draw sets
		// only the pipeline again, so its pixel-shader group can come from the stage skip. Its writes must still be noted and
		// packed (the clear's pack emptied the pending list)
		{
			FBufferRHIRef Mask = T19Buffer(RHICmdList, TEXT("T19SkipClear"), Bytes);
			FUnorderedAccessViewRHIRef Narrow = T19TypedUAV(RHICmdList, Mask, PF_R8_UINT);
			FUnorderedAccessViewRHIRef Wide = T19TypedUAV(RHICmdList, Mask, PF_R32G32B32A32_UINT);
			FPixelShaderRHIRef Writer = T19PixelWriteShader(Bytes, 3);
			FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T19Skip"));
			FGraphicsPipelineStateInitializer Init;
			auto Begin = [&](ERenderTargetActions Actions)
			{
				FRHIRenderPassInfo Pass(Target, Actions);
				RHICmdList.BeginRenderPass(Pass, TEXT("T19Skip"));
				RHICmdList.ApplyCachedRenderTargets(Init);
				Init.BoundShaderState.VertexDeclarationRHI = PipelineStateCache::GetOrCreateVertexDeclaration(FVertexDeclarationElementList());
				Init.BoundShaderState.VertexShaderRHI = GShaders.Quad;
				Init.BoundShaderState.PixelShaderRHI = Writer.GetReference();
				Init.BlendState = TStaticBlendState<>::GetRHI();
				Init.RasterizerState = TStaticRasterizerState<>::GetRHI();
				Init.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
				Init.PrimitiveType = PT_TriangleList;
				SetGraphicsPipelineState(RHICmdList, Init, 0);
			};
			Begin(ERenderTargetActions::Clear_Store);
			FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
			Parameters.SetUAVParameter(0, Narrow);
			RHICmdList.SetBatchedShaderParameters(Writer.GetReference(), Parameters);
			RHICmdList.DrawPrimitive(0, 2, 1);
			RHICmdList.EndRenderPass();
			RHICmdList.ClearUAVUint(Wide, FUintVector4(0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu));
			Begin(ERenderTargetActions::Load_Store);
			RHICmdList.DrawPrimitive(0, 2, 1);
			RHICmdList.EndRenderPass();
			const TArray<uint8> Packed = T19Packed(RHICmdList, Mask, Bytes);
			const int32 Bad = T19FirstBad(Packed, 0, Bytes, 3);
			Leg(TEXT("skipclear"), Bad < 0, FString::Printf(TEXT("packed[0]=%02x first_bad=%d"), Packed[0], Bad));
		}

		// nextframe: a buffer with a narrow view but no twin is cleared through a 32-bit view, then written through a 32-bit
		// view, and the work is submitted; the next narrow read sees the write (the clear makes no twin that the write would miss)
		{
			FBufferRHIRef Buffer = T19Buffer(RHICmdList, TEXT("T19NextFrame"), Bytes);
			FShaderResourceViewRHIRef Narrow = T19TypedSRV(RHICmdList, Buffer, PF_R8_UINT);
			FUnorderedAccessViewRHIRef Wide = T19TypedUAV(RHICmdList, Buffer, PF_R32_UINT);
			RHICmdList.ClearUAVUint(Wide, FUintVector4(0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu));
			T19Dispatch(RHICmdList, T19WriteShader(0, Bytes / 4, 0x0B0B0B0Bu).GetReference(), Wide, Bytes / 4);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const TArray<uint32> Values = T19ViewValues(RHICmdList, Narrow, Bytes);
			int32 Bad = -1;
			for (int32 Index = 0; Index < int32(Bytes) && Bad < 0; ++Index) { if (Values[Index] != 0x0Bu) { Bad = Index; } }
			Leg(TEXT("nextframe"), Bad < 0, FString::Printf(TEXT("view[0]=%02x first_bad=%d"), Values[0], Bad));
		}

		Report(TEXT("T19-twin-coherence"), bAll, Detail.TrimStart());
	}

	// T24 (UE-413119) subword_lock: a CPU write (lock and unlock) of an R8_UINT buffer whose offset or end is not on a 4-byte
	// boundary. WebGPU writes and copies buffers in whole 4-byte words; the bytes of the first and last word outside the write
	// are another element's and must keep their values. Each case runs in both upload paths: with the command buffer being
	// recorded open after a draw (the write goes in its order) and as the first command after a submit (a queue write). The
	// packed bytes and the R8_UINT view (the typed-buffer twin) are both read back
	void T24SubwordLock(FRHICommandListImmediate& RHICmdList)
	{
		constexpr uint32 Elements = 16;
		struct FCase { const TCHAR* Name; uint32 Offset; uint32 Size; };
		const FCase Cases[] = {
			{ TEXT("both"), 2, 4 },      // BUG.md: offset 2 size 4, elements 0-1 and 6-7 share its two words
			{ TEXT("end"), 4, 3 },       // the end unaligned only: element 7 shares the last word
			{ TEXT("start"), 1, 3 },     // the start unaligned only: element 0 shares the first word
			{ TEXT("inside"), 9, 2 },    // inside one word: elements 8 and 11 share it
			{ TEXT("aligned"), 4, 8 },   // the aligned fast path, for comparison
		};
		for (int32 Arm = 0; Arm < 2; ++Arm)
		{
			const TCHAR* ArmName = Arm == 0 ? TEXT("encoder") : TEXT("first");
			for (const FCase& Case : Cases)
			{
				FBufferRHIRef Buffer = T19Buffer(RHICmdList, TEXT("T24SubwordLock"), Elements);
				FShaderResourceViewRHIRef View = T19TypedSRV(RHICmdList, Buffer, PF_R8_UINT);
				uint8 Expected[Elements];
				{
					uint8* Fill = static_cast<uint8*>(RHICmdList.LockBuffer(Buffer, 0, Elements, RLM_WriteOnly));
					for (uint32 Index = 0; Index < Elements; ++Index)
					{
						Expected[Index] = uint8(0x11 + Index);
						Fill[Index] = Expected[Index];
					}
					RHICmdList.UnlockBuffer(Buffer);
				}
				T19ViewValues(RHICmdList, View, Elements);   // the twin exists before the write, as in a game's later frames
				if (Arm == 0)
				{
					FTextureRHIRef Target = MakeTarget(RHICmdList, TEXT("T24"));
					DrawTriangle(RHICmdList, Target);   // the command buffer being recorded stays open, its pass ended
				}
				else
				{
					RHICmdList.SubmitAndBlockUntilGPUIdle();   // nothing recorded: the write is the first command
				}
				uint8* Write = static_cast<uint8*>(RHICmdList.LockBuffer(Buffer, Case.Offset, Case.Size, RLM_WriteOnly));
				for (uint32 Index = 0; Index < Case.Size; ++Index)
				{
					Write[Index] = uint8(0xA1 + Index);
					Expected[Case.Offset + Index] = uint8(0xA1 + Index);
				}
				RHICmdList.UnlockBuffer(Buffer);
				const TArray<uint8> Packed = T19Packed(RHICmdList, Buffer, Elements);
				const TArray<uint32> Viewed = T19ViewValues(RHICmdList, View, Elements);
				FString Got, Seen;
				int32 BadPacked = -1, BadView = -1;
				for (uint32 Index = 0; Index < Elements; ++Index)
				{
					Got += FString::Printf(TEXT("%02x"), Packed[Index]);
					Seen += FString::Printf(TEXT("%02x"), Viewed[Index] & 0xFFu);
					if (BadPacked < 0 && Packed[Index] != Expected[Index]) { BadPacked = int32(Index); }
					if (BadView < 0 && Viewed[Index] != Expected[Index]) { BadView = int32(Index); }
				}
				Report(*FString::Printf(TEXT("T24-subword_lock-%s-%s"), ArmName, Case.Name), BadPacked < 0 && BadView < 0,
					FString::Printf(TEXT("offset %u size %u packed %s view %s first_bad packed %d view %d"), Case.Offset, Case.Size, *Got, *Seen, BadPacked, BadView));
			}
		}
	}

	// T18: the readback hand-over (FWebGPUReadbackLanding, WebGPUReadback.cpp) of staging buffers and CPU-readback textures.
	// A map lands while a reader holds the previous result, after a newer one, or fails; a reader locks twice; a lock waits
	// past its deadline. Each leg checks one rule of the hand-over

	uint32 T18Word(uint32 Index, uint32 Salt) { return (Index + 1) * 0x9E3779B1u ^ Salt; }

	FBufferRHIRef T18Source(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, uint32 Words, uint32 Salt)
	{
		TResourceArray<uint32> Data;
		Data.SetNumUninitialized(Words);
		for (uint32 Index = 0; Index < Words; ++Index)
		{
			Data[Index] = T18Word(Index, Salt);
		}
		return RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateStructured<uint32>(Name, Words)
			.AddUsage(BUF_ShaderResource).SetInitialState(ERHIAccess::SRVCompute).SetInitActionResourceArray(&Data));
	}

	/** A Width x Height RGBA8 source texture whose every byte is Value */
	FTextureRHIRef T18Texture(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, uint32 Width, uint32 Height, uint8 Value)
	{
		FTextureRHIRef Texture = RHICmdList.CreateTexture(FRHITextureCreateDesc::Create2D(Name, Width, Height, PF_R8G8B8A8)
			.SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::CopySrc));
		TArray<uint8> Texels;
		Texels.Init(Value, Width * Height * 4);
		RHICmdList.UpdateTexture2D(Texture, 0, FUpdateTextureRegion2D(0, 0, 0, 0, Width, Height), Width * 4, Texels.GetData());
		return Texture;
	}

	FTextureRHIRef T18ReadbackTexture(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, uint32 Width, uint32 Height)
	{
		return RHICmdList.CreateTexture(FRHITextureCreateDesc::Create2D(Name, Width, Height, PF_R8G8B8A8)
			.SetFlags(ETextureCreateFlags::CPUReadback).SetInitialState(ERHIAccess::CopyDest));
	}

	const FWebGPUReadbackLanding& T18Landing(FRHIStagingBuffer* Staging) { return static_cast<FWebGPUStagingBuffer*>(Staging)->Landing; }
	const FWebGPUReadbackLanding& T18Landing(FRHITexture* Texture) { return *static_cast<FWebGPUTexture*>(Texture->GetTextureBaseRHI())->Readback; }

	/** Waits (up to 5 s) until every copy into the destination up to Generation has resolved (landed or failed) */
	bool T18WaitResolved(const FWebGPUReadbackLanding& Landing, uint32 Generation)
	{
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while (Landing.ResolvedThrough.load() < Generation && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return Landing.ResolvedThrough.load() >= Generation;
	}

	/** The index of the first of Words words of Data that is not Salt's pattern: -1 when none, -2 when Data is null */
	int32 T18FirstBadWord(const void* Data, uint32 Words, uint32 Salt)
	{
		if (!Data)
		{
			return -2;
		}
		const uint32* Read = static_cast<const uint32*>(Data);
		for (uint32 Index = 0; Index < Words; ++Index)
		{
			if (Read[Index] != T18Word(Index, Salt))
			{
				return int32(Index);
			}
		}
		return -1;
	}

	/** The index of the first of Count bytes of Data that is not Value: -1 when none, -2 when Data is null */
	int32 T18FirstBadByte(const void* Data, uint32 Count, uint8 Value)
	{
		if (!Data)
		{
			return -2;
		}
		const uint8* Read = static_cast<const uint8*>(Data);
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			if (Read[Index] != Value)
			{
				return int32(Index);
			}
		}
		return -1;
	}

#if !UE_BUILD_SHIPPING
	/** The test cvars of the hand-over (WebGPUReadback.cpp); each leg sets what it needs and clears all of them after it */
	struct FT18CVars
	{
		IConsoleVariable* Delay = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.DelayMapCallback"));
		IConsoleVariable* Until = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.HoldMapUntilReleased"));
		IConsoleVariable* FailMap = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.FailMap"));
		IConsoleVariable* TimeoutMs = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.LockTimeoutMs"));
		IConsoleVariable* ReleaseBetween = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.ReleaseBetweenWaitAndRead"));
		IConsoleVariable* AllowDoubleLock = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.AllowDoubleLock"));
		IConsoleVariable* FailMapRead = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.FailMapRead"));
		bool Found() const { return Delay && Until && FailMap && TimeoutMs && ReleaseBetween && AllowDoubleLock && FailMapRead; }
		static void Set(IConsoleVariable* CVar, int32 Value) { CVar->Set(Value, ECVF_SetByCode); }
		void Clear() const
		{
			for (IConsoleVariable* CVar : { Delay, Until, FailMap, TimeoutMs, ReleaseBetween, AllowDoubleLock, FailMapRead })
			{
				Set(CVar, 0);
			}
		}
	};

	/** Waits (up to 5 s) until a held hand-over has run since Before (WebGPUTestHeldMapsRun) */
	bool T18WaitHeldRun(int32 Before)
	{
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while (UE::WebGPU::WebGPUTestHeldMapsRun() <= Before && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return UE::WebGPU::WebGPUTestHeldMapsRun() > Before;
	}

	/** Waits (up to 5 s) until a map's hand-over is held (its callback ran and r.WebGPU.Test.DelayMapCallback boxed it) */
	bool T18WaitHeld()
	{
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while (UE::WebGPU::WebGPUTestHeldMapsWaiting() == 0 && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return UE::WebGPU::WebGPUTestHeldMapsWaiting() > 0;
	}

	/** Waits (up to 5 s) until an unheld hand-over has run since Before (WebGPUTestHandOversRun): a map that resolved */
	bool T18WaitHandOver(int32 Before)
	{
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while (UE::WebGPU::WebGPUTestHandOversRun() <= Before && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return UE::WebGPU::WebGPUTestHandOversRun() > Before;
	}

	/** Runs the held hand-overs on the executor (a held hand-over releases references, so never on this thread) */
	void T18ReleaseHeld()
	{
		GWebGPUExecutor.EnqueueAndWait([]() { UE::WebGPU::WebGPUTestReleaseHeldMaps(true); });
	}
#endif

	void T18Readbacks(FRHICommandListImmediate& RHICmdList)
	{
		FString Detail;
		bool bAll = true;
		auto Leg = [&Detail, &bAll](const TCHAR* Name, bool bOk, const FString& What)
		{
			Detail += FString::Printf(TEXT(" %s=%s(%s)"), Name, bOk ? TEXT("ok") : TEXT("bad"), *What);
			bAll &= bOk;
		};
		constexpr uint32 SmallWords = 64, LargeWords = 16384;
		constexpr uint32 TexWidth = 64, TexHeight = 4, TexBytes = TexWidth * TexHeight * 4;
		FBufferRHIRef Small = T18Source(RHICmdList, TEXT("T18Small"), SmallWords, 0x1111u);
		FBufferRHIRef Large = T18Source(RHICmdList, TEXT("T18Large"), LargeWords, 0x2222u);
		FTextureRHIRef First = T18Texture(RHICmdList, TEXT("T18First"), TexWidth, TexHeight, 0x31);
		FTextureRHIRef Second = T18Texture(RHICmdList, TEXT("T18Second"), TexWidth, TexHeight, 0x32);
		auto Map = [&RHICmdList](FRHITexture* Readback) -> const uint8*
		{
			void* Data = nullptr;
			int32 Width = 0, Height = 0;
			RHICmdList.MapStagingSurface(Readback, Data, Width, Height);
			return static_cast<const uint8*>(Data);
		};

		// hold: a lock keeps its memory, unchanged, while a larger copy into the same staging buffer lands; the next lock gets it
		GCurrentTest = TEXT("T18Readbacks:hold");
		{
			FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
			RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const void* Held = RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
			RHICmdList.CopyToStagingBuffer(Large, Staging, 0, LargeWords * 4);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const bool bLanded = T18WaitResolved(T18Landing(Staging), 2);
			const bool bSameMemory = Held && static_cast<const uint8*>(Held) == T18Landing(Staging).Contents.GetData();
			const int32 Bad = T18FirstBadWord(Held, SmallWords, 0x1111u);
			RHICmdList.UnlockStagingBuffer(Staging);
			const int32 BadNext = T18FirstBadWord(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, LargeWords * 4), LargeWords, 0x2222u);
			RHICmdList.UnlockStagingBuffer(Staging);
			Leg(TEXT("hold"), bLanded && bSameMemory && Bad == -1 && BadNext == -1,
				FString::Printf(TEXT("landed=%d same_memory=%d first_bad=%d next_first_bad=%d"), bLanded, bSameMemory, Bad, BadNext));
		}

		// short_after_long: two long copies, each locked (the second lock gives the first long copy's memory back as the spare),
		// then a short copy, whose map reads into that recycled memory. A lock past the short copy's end reads zeros there,
		// never the long copy's old bytes, from the start and from an offset past the short copy
		GCurrentTest = TEXT("T18Readbacks:short_after_long");
		{
			FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
			for (int32 Long = 0; Long < 2; ++Long)
			{
				RHICmdList.CopyToStagingBuffer(Large, Staging, 0, LargeWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				RHICmdList.LockStagingBuffer(Staging, nullptr, 0, LargeWords * 4);
				RHICmdList.UnlockStagingBuffer(Staging);
			}
			RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const bool bResolved = T18WaitResolved(T18Landing(Staging), 3);
			const uint8* Whole = static_cast<const uint8*>(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, LargeWords * 4));
			const int32 Bad = T18FirstBadWord(Whole, SmallWords, 0x1111u);
			const int32 TailBad = T18FirstBadByte(Whole ? Whole + SmallWords * 4 : nullptr, (LargeWords - SmallWords) * 4, 0);
			RHICmdList.UnlockStagingBuffer(Staging);
			const int32 OffsetBad = T18FirstBadByte(RHICmdList.LockStagingBuffer(Staging, nullptr, SmallWords * 4, (LargeWords - SmallWords) * 4),
				(LargeWords - SmallWords) * 4, 0);
			RHICmdList.UnlockStagingBuffer(Staging);
			Leg(TEXT("short_after_long"), bResolved && Bad == -1 && TailBad == -1 && OffsetBad == -1,
				FString::Printf(TEXT("resolved=%d first_bad=%d tail_first_nonzero=%d offset_first_nonzero=%d"), bResolved, Bad, TailBad, OffsetBad));
		}

		// tex_short_after_long: the same for a CPU-readback texture: two whole-texture copies, each mapped, then a copy of its first
		// row only. The map returns the extent's size: the row's texels, then the rows the copy did not touch as the earlier copies
		// left them (the texture's contents, as D3D12 keeps them; UE-413060), never zeros or recycled memory
		GCurrentTest = TEXT("T18Readbacks:tex_short_after_long");
		{
			FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
			for (int32 Long = 0; Long < 2; ++Long)
			{
				RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo());
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				Map(Readback);
				RHICmdList.UnmapStagingSurface(Readback);
			}
			FRHICopyTextureInfo Row;
			Row.Size = FIntVector(TexWidth, 1, 1);
			RHICmdList.CopyTexture(Second, Readback, Row);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const bool bResolved = T18WaitResolved(T18Landing(Readback), 3);
			const uint8* Texels = Map(Readback);
			const int32 Bad = T18FirstBadByte(Texels, TexWidth * 4, 0x32);
			const int32 TailBad = T18FirstBadByte(Texels ? Texels + TexWidth * 4 : nullptr, TexBytes - TexWidth * 4, 0x31);
			RHICmdList.UnmapStagingSurface(Readback);
			Leg(TEXT("tex_short_after_long"), bResolved && Bad == -1 && TailBad == -1,
				FString::Printf(TEXT("resolved=%d first_bad=%d tail_first_not_kept=%d"), bResolved, Bad, TailBad));
		}

#if !UE_BUILD_SHIPPING
		const FT18CVars CVars;
		if (!CVars.Found())
		{
			Leg(TEXT("cvars"), false, TEXT("an r.WebGPU.Test cvar of the hand-over is missing"));
		}
		else
		{
			CVars.Clear();
			// stale: the first of two copies into one staging buffer lands after the second (held until the second's hand-over
			// ran). It must not publish: the lock returns the second copy. The leg fails if the held hand-over never ran
			GCurrentTest = TEXT("T18Readbacks:stale");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				const int32 HeldBefore = UE::WebGPU::WebGPUTestHeldMapsRun();
				FT18CVars::Set(CVars.Delay, 1);
				RHICmdList.CopyToStagingBuffer(Large, Staging, 0, SmallWords * 4);
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const bool bResolved = T18WaitResolved(T18Landing(Staging), 2);
				const bool bHeldRan = T18WaitHeldRun(HeldBefore);
				const int32 Bad = T18FirstBadWord(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4), SmallWords, 0x1111u);
				RHICmdList.UnlockStagingBuffer(Staging);
				CVars.Clear();
				Leg(TEXT("stale"), bResolved && bHeldRan && Bad == -1, FString::Printf(TEXT("resolved=%d held_ran=%d first_bad=%d"), bResolved, bHeldRan, Bad));
			}

			// stale_texture: the same for two copies into one CPU-readback texture, read with MapStagingSurface
			GCurrentTest = TEXT("T18Readbacks:stale_texture");
			{
				FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
				const int32 HeldBefore = UE::WebGPU::WebGPUTestHeldMapsRun();
				FT18CVars::Set(CVars.Delay, 1);
				RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo());
				RHICmdList.CopyTexture(Second, Readback, FRHICopyTextureInfo());
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const bool bHeldRan = T18WaitHeldRun(HeldBefore);
				const uint8* Texels = Map(Readback);
				const int32 Bad = T18FirstBadByte(Texels, TexBytes, 0x32);
				RHICmdList.UnmapStagingSurface(Readback);
				CVars.Clear();
				Leg(TEXT("stale_texture"), bHeldRan && Bad == -1, FString::Printf(TEXT("held_ran=%d first_bad=%d"), bHeldRan, Bad));
			}

			// fail_newer: the older copy is held (released on the executor) while the newer one's map fails. The failed newer map
			// must not make the older pending one look resolved (the count stays 0), and the lock then returns the older bytes
			GCurrentTest = TEXT("T18Readbacks:fail_newer");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				const int32 HeldBefore = UE::WebGPU::WebGPUTestHeldMapsRun();
				const int32 HandOversBefore = UE::WebGPU::WebGPUTestHandOversRun();
				FT18CVars::Set(CVars.Until, 1);
				FT18CVars::Set(CVars.Delay, 1);
				FT18CVars::Set(CVars.FailMap, 2);
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);   // generation 1: held
				RHICmdList.CopyToStagingBuffer(Large, Staging, 0, SmallWords * 4);   // generation 2: fails
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const bool bHeld = T18WaitHeld();
				const bool bFailedRan = T18WaitHandOver(HandOversBefore);   // the failed newer map has resolved: a wrong count shows now
				const uint32 ResolvedWhileHeld = T18Landing(Staging).ResolvedThrough.load();
				FT18CVars::Set(CVars.Until, 0);
				T18ReleaseHeld();
				const bool bResolved = T18WaitResolved(T18Landing(Staging), 2);
				const bool bHeldRan = T18WaitHeldRun(HeldBefore);
				const int32 Bad = T18FirstBadWord(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4), SmallWords, 0x1111u);
				RHICmdList.UnlockStagingBuffer(Staging);
				CVars.Clear();
				Leg(TEXT("fail_newer"), bHeld && bFailedRan && ResolvedWhileHeld == 0 && bResolved && bHeldRan && Bad == -1,
					FString::Printf(TEXT("held=%d failed_map_resolved=%d resolved_while_held=%u resolved=%d held_ran=%d first_bad=%d"), bHeld, bFailedRan,
						ResolvedWhileHeld, bResolved, bHeldRan, Bad));
			}

			// fail_newest: two copies of distinct bytes, the second's map fails (its landing poisoned), nothing held: the lock
			// returns the first copy's bytes promptly, never the failed map's, and logs once that the newest copy failed (a second
			// lock logs nothing more)
			GCurrentTest = TEXT("T18Readbacks:fail_newest");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				const int32 Newest0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				FT18CVars::Set(CVars.FailMap, 2);
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
				RHICmdList.CopyToStagingBuffer(Large, Staging, 0, SmallWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const double Start = FPlatformTime::Seconds();
				const void* Data = RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
				const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
				const int32 Bad = T18FirstBadWord(Data, SmallWords, 0x1111u);
				RHICmdList.UnlockStagingBuffer(Staging);
				RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
				RHICmdList.UnlockStagingBuffer(Staging);
				const int32 Newest = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed) - Newest0;
				const int32 NewestCount = UE::WebGPU::WebGPUTestReadbackWarningCount(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				CVars.Clear();
				Leg(TEXT("fail_newest"), Bad == -1 && Ms < 1000.0 && Newest == 1 && NewestCount == 1,
					FString::Printf(TEXT("first_bad=%d lock_ms=%.1f newest_failed_messages=%d newest_failed_count=%d"), Bad, Ms, Newest, NewestCount));
			}

			// fail_read: two copies of distinct bytes, the second's map succeeds and its read fails (r.WebGPU.Test.FailMapRead,
			// its landing poisoned): a failed read is a failed map. The lock returns the first copy's bytes, never the failed
			// read's, and logs once that the newest copy failed, counting 1
			GCurrentTest = TEXT("T18Readbacks:fail_read");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				const int32 Newest0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				FT18CVars::Set(CVars.FailMapRead, 2);
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
				RHICmdList.CopyToStagingBuffer(Large, Staging, 0, SmallWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const int32 Bad = T18FirstBadWord(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4), SmallWords, 0x1111u);
				RHICmdList.UnlockStagingBuffer(Staging);
				const int32 Newest = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed) - Newest0;
				const int32 NewestCount = UE::WebGPU::WebGPUTestReadbackWarningCount(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				CVars.Clear();
				Leg(TEXT("fail_read"), Bad == -1 && Newest == 1 && NewestCount == 1,
					FString::Printf(TEXT("first_bad=%d newest_failed_messages=%d newest_failed_count=%d"), Bad, Newest, NewestCount));
			}

			// fail_only: one copy whose map fails: the lock returns zeros promptly (never the poisoned landing, never a hang), and
			// the all-failed message is logged once for the buffer
			GCurrentTest = TEXT("T18Readbacks:fail_only");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				const int32 Empty0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::AllFailed);
				FT18CVars::Set(CVars.FailMap, 1);
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const double Start = FPlatformTime::Seconds();
				const int32 Bad = T18FirstBadByte(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4), SmallWords * 4, 0);
				const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
				RHICmdList.UnlockStagingBuffer(Staging);
				RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
				RHICmdList.UnlockStagingBuffer(Staging);
				const int32 Empty = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::AllFailed) - Empty0;
				CVars.Clear();
				Leg(TEXT("fail_only"), Bad == -1 && Ms < 1000.0 && Empty == 1, FString::Printf(TEXT("first_bad=%d lock_ms=%.1f all_failed_messages=%d"), Bad, Ms, Empty));
			}

			// timeout_msg and tex_timeout_msg: the only copy is held and fails; the read waits 50 ms and gives up with it
			// unresolved, and the held map resolves right after the read's snapshot (r.WebGPU.Test.ReleaseBetweenWaitAndRead).
			// The read reports its snapshot: "timed out", not "all failed", and returns zeros. A later read, every copy now
			// resolved and none landed, logs the all-failed message (its own once-flag), and a third read logs nothing more
			auto TimeoutLeg = [&CVars](const TCHAR* Name, TFunctionRef<void()> Issue, TFunctionRef<const uint8*()> Read, TFunctionRef<void()> Done,
				const FWebGPUReadbackLanding& Landing, uint32 Bytes, TFunction<void(const TCHAR*, bool, const FString&)> Out)
			{
				const int32 Timeout0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::Timeout), Empty0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::AllFailed);
				FT18CVars::Set(CVars.Until, 1);
				FT18CVars::Set(CVars.Delay, 1);
				FT18CVars::Set(CVars.FailMap, 1);
				Issue();
				const bool bHeld = T18WaitHeld();
				FT18CVars::Set(CVars.TimeoutMs, 50);
				FT18CVars::Set(CVars.ReleaseBetween, 1);
				const int32 Bad = T18FirstBadByte(Read(), Bytes, 0);
				Done();
				FT18CVars::Set(CVars.ReleaseBetween, 0);
				FT18CVars::Set(CVars.TimeoutMs, 0);
				const int32 Timeout1 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::Timeout) - Timeout0, Empty1 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::AllFailed) - Empty0;
				const bool bResolved = T18WaitResolved(Landing, 1);
				const int32 BadLater = T18FirstBadByte(Read(), Bytes, 0);
				Done();
				Read();
				Done();
				const int32 Timeout2 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::Timeout) - Timeout0, Empty2 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::AllFailed) - Empty0;
				CVars.Clear();
				Out(Name, bHeld && Bad == -1 && Timeout1 == 1 && Empty1 == 0 && bResolved && BadLater == -1 && Timeout2 == 1 && Empty2 == 1,
					FString::Printf(TEXT("held=%d first_bad=%d timeout_messages=%d all_failed_messages=%d resolved=%d later_first_bad=%d then_timeout=%d then_all_failed=%d"),
						bHeld, Bad, Timeout1, Empty1, bResolved, BadLater, Timeout2, Empty2));
			};
			// timeout_early: generation 1 held, generation 2 lands first (resolved early); the lock waits 50 ms and gives up. Its
			// message counts 1 copy unresolved, not 2 (the early one is resolved)
			GCurrentTest = TEXT("T18Readbacks:timeout_early");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				const int32 Timeout0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::Timeout);
				const int32 HandOversBefore = UE::WebGPU::WebGPUTestHandOversRun();
				FT18CVars::Set(CVars.Until, 1);
				FT18CVars::Set(CVars.Delay, 1);
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);   // generation 1: held
				RHICmdList.CopyToStagingBuffer(Large, Staging, 0, SmallWords * 4);   // generation 2: lands
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const bool bHeld = T18WaitHeld();
				const bool bEarlyRan = T18WaitHandOver(HandOversBefore);
				FT18CVars::Set(CVars.TimeoutMs, 50);
				RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
				RHICmdList.UnlockStagingBuffer(Staging);
				const int32 Timeout = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::Timeout) - Timeout0;
				const int32 Unresolved = UE::WebGPU::WebGPUTestReadbackWarningCount(UE::WebGPU::EWebGPUReadbackWarning::Timeout);
				FT18CVars::Set(CVars.Until, 0);
				T18ReleaseHeld();
				CVars.Clear();
				Leg(TEXT("timeout_early"), bHeld && bEarlyRan && Timeout == 1 && Unresolved == 1,
					FString::Printf(TEXT("held=%d early_resolved=%d timeout_messages=%d unresolved_reported=%d"), bHeld, bEarlyRan, Timeout, Unresolved));
			}
			GCurrentTest = TEXT("T18Readbacks:timeout_msg");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				TimeoutLeg(TEXT("timeout_msg"),
					[&]() { RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4); RHICmdList.SubmitAndBlockUntilGPUIdle(); },
					[&]() { return static_cast<const uint8*>(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4)); },
					[&]() { RHICmdList.UnlockStagingBuffer(Staging); },
					T18Landing(Staging), SmallWords * 4, Leg);
			}
			GCurrentTest = TEXT("T18Readbacks:tex_timeout_msg");
			{
				FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
				TimeoutLeg(TEXT("tex_timeout_msg"),
					[&]() { RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo()); RHICmdList.SubmitAndBlockUntilGPUIdle(); },
					[&]() { return Map(Readback); },
					[&]() { RHICmdList.UnmapStagingSurface(Readback); },
					T18Landing(Readback), TexBytes, Leg);
			}

			// double_lock: a second lock before Unlock (the path of builds without checks, forced by the test cvar) returns the
			// first lock's memory with its bytes unchanged although a newer copy landed; a larger third lock gets memory of its
			// own with the locked copy's words, then zeros; only the last Unlock ends the lock, and a fresh lock after it hands
			// over the newer copy
			GCurrentTest = TEXT("T18Readbacks:double_lock");
			{
				FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
				FT18CVars::Set(CVars.AllowDoubleLock, 1);
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const void* First1 = RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
				RHICmdList.CopyToStagingBuffer(Large, Staging, 0, SmallWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const bool bResolved = T18WaitResolved(T18Landing(Staging), 2);
				const void* Again = RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
				const void* Larger = RHICmdList.LockStagingBuffer(Staging, nullptr, 0, LargeWords * 4);
				const int32 Bad = T18FirstBadWord(First1, SmallWords, 0x1111u);
				const int32 LargerCopyBad = T18FirstBadWord(Larger, SmallWords, 0x1111u);
				const int32 LargerBad = T18FirstBadByte(Larger ? static_cast<const uint8*>(Larger) + SmallWords * 4 : nullptr, (LargeWords - SmallWords) * 4, 0);
				RHICmdList.UnlockStagingBuffer(Staging);
				RHICmdList.UnlockStagingBuffer(Staging);
				const int32 DepthAfterTwo = static_cast<FWebGPUStagingBuffer*>(Staging.GetReference())->GetLockDepth();
				RHICmdList.UnlockStagingBuffer(Staging);
				const int32 DepthAfter = static_cast<FWebGPUStagingBuffer*>(Staging.GetReference())->GetLockDepth();
				const int32 NextBad = T18FirstBadWord(RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4), SmallWords, 0x2222u);
				RHICmdList.UnlockStagingBuffer(Staging);
				CVars.Clear();
				Leg(TEXT("double_lock"), bResolved && First1 && Again == First1 && Bad == -1 && Larger && Larger != First1 && LargerCopyBad == -1
					&& LargerBad == -1 && DepthAfterTwo == 1 && DepthAfter == 0 && NextBad == -1,
					FString::Printf(TEXT("resolved=%d same_pointer=%d first_bad=%d larger_copy_bad=%d larger_tail_nonzero=%d depth_after_two_unlocks=%d depth_after=%d next_first_bad=%d"),
						bResolved, First1 && Again == First1, Bad, LargerCopyBad, LargerBad, DepthAfterTwo, DepthAfter, NextBad));
			}

			// tex_double_map: the same for a staging surface: a second map before Unmap returns the first map's bytes, only the
			// last unmap frees them, and a fresh map after it reads the newer copy
			GCurrentTest = TEXT("T18Readbacks:tex_double_map");
			{
				FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
				FT18CVars::Set(CVars.AllowDoubleLock, 1);
				RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo());
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const uint8* First1 = Map(Readback);
				RHICmdList.CopyTexture(Second, Readback, FRHICopyTextureInfo());
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const bool bResolved = T18WaitResolved(T18Landing(Readback), 2);
				const uint8* Again = Map(Readback);
				const int32 Bad = T18FirstBadByte(First1, TexBytes, 0x31);
				RHICmdList.UnmapStagingSurface(Readback);
				const int32 StillBad = T18FirstBadByte(First1, TexBytes, 0x31);   // the first map's bytes live until the last unmap
				RHICmdList.UnmapStagingSurface(Readback);
				const int32 NextBad = T18FirstBadByte(Map(Readback), TexBytes, 0x32);
				RHICmdList.UnmapStagingSurface(Readback);
				CVars.Clear();
				Leg(TEXT("tex_double_map"), bResolved && First1 && Again == First1 && Bad == -1 && StillBad == -1 && NextBad == -1,
					FString::Printf(TEXT("resolved=%d same_pointer=%d first_bad=%d after_one_unmap_bad=%d next_first_bad=%d"),
						bResolved, First1 && Again == First1, Bad, StillBad, NextBad));
			}

			// tex_fail_only: the only copy into a CPU-readback texture fails: the map returns zeros of the extent's size (never a
			// null pointer or the poisoned landing), promptly, and the all-failed message is logged once
			GCurrentTest = TEXT("T18Readbacks:tex_fail_only");
			{
				FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
				const int32 Empty0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::AllFailed);
				FT18CVars::Set(CVars.FailMap, 1);
				RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo());
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const double Start = FPlatformTime::Seconds();
				const int32 Bad = T18FirstBadByte(Map(Readback), TexBytes, 0);
				const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
				RHICmdList.UnmapStagingSurface(Readback);
				const int32 Empty = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::AllFailed) - Empty0;
				CVars.Clear();
				Leg(TEXT("tex_fail_only"), Bad == -1 && Ms < 1000.0 && Empty == 1, FString::Printf(TEXT("first_bad=%d map_ms=%.1f all_failed_messages=%d"), Bad, Ms, Empty));
			}

			// tex_fail_newer: the older texture copy is held while the newer one fails: the count stays 0 while it is held, the map
			// does not return before the release, and it then returns the older copy's texels
			GCurrentTest = TEXT("T18Readbacks:tex_fail_newer");
			{
				FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
				const int32 HandOversBefore = UE::WebGPU::WebGPUTestHandOversRun();
				FT18CVars::Set(CVars.Until, 1);
				FT18CVars::Set(CVars.Delay, 1);
				FT18CVars::Set(CVars.FailMap, 2);
				RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo());    // generation 1: held
				RHICmdList.CopyTexture(Second, Readback, FRHICopyTextureInfo());   // generation 2: fails
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const bool bHeld = T18WaitHeld();
				const bool bFailedRan = T18WaitHandOver(HandOversBefore);   // the failed newer map has resolved: a wrong count shows now
				const uint32 ResolvedWhileHeld = T18Landing(Readback).ResolvedThrough.load();
				FT18CVars::Set(CVars.Until, 0);
				// with threads, the release comes from another thread while the map waits; the map must return only after it. The
				// releaser records when it releases, right before it does
				const bool bThreads = FPlatformProcess::SupportsMultithreading();
				std::atomic<double> ReleasedAt{0.0};
				TFuture<void> Releaser;
				if (bThreads)
				{
					Releaser = Async(EAsyncExecution::Thread, [&ReleasedAt]()
					{
						FPlatformProcess::SleepNoStats(0.2f);
						ReleasedAt.store(FPlatformTime::Seconds());
						T18ReleaseHeld();
					});
				}
				else
				{
					ReleasedAt.store(FPlatformTime::Seconds());
					T18ReleaseHeld();
				}
				const int32 Bad = T18FirstBadByte(Map(Readback), TexBytes, 0x31);
				const double ReturnedAt = FPlatformTime::Seconds();
				RHICmdList.UnmapStagingSurface(Readback);
				if (bThreads)
				{
					Releaser.Wait();
				}
				CVars.Clear();
				const double Released = ReleasedAt.load();
				const bool bWaitedForRelease = Released > 0.0 && ReturnedAt >= Released;
				Leg(TEXT("tex_fail_newer"), bHeld && bFailedRan && ResolvedWhileHeld == 0 && bWaitedForRelease && Bad == -1,
					FString::Printf(TEXT("held=%d failed_map_resolved=%d resolved_while_held=%u returned_after_release_ms=%.1f waited_for_release=%d first_bad=%d"), bHeld,
						bFailedRan, ResolvedWhileHeld, (ReturnedAt - Released) * 1000.0, bWaitedForRelease, Bad));
			}

			// tex_fail_newest: two texture copies of distinct texels, the newest fails: the map returns the first copy's texels and
			// logs once that the newest copy failed (a second map logs nothing more)
			GCurrentTest = TEXT("T18Readbacks:tex_fail_newest");
			{
				FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
				const int32 Newest0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				FT18CVars::Set(CVars.FailMap, 2);
				RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo());
				RHICmdList.CopyTexture(Second, Readback, FRHICopyTextureInfo());
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const double Start = FPlatformTime::Seconds();
				const int32 Bad = T18FirstBadByte(Map(Readback), TexBytes, 0x31);
				const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
				RHICmdList.UnmapStagingSurface(Readback);
				Map(Readback);
				RHICmdList.UnmapStagingSurface(Readback);
				const int32 Newest = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed) - Newest0;
				const int32 NewestCount = UE::WebGPU::WebGPUTestReadbackWarningCount(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				CVars.Clear();
				Leg(TEXT("tex_fail_newest"), Bad == -1 && Ms < 1000.0 && Newest == 1 && NewestCount == 1,
					FString::Printf(TEXT("first_bad=%d map_ms=%.1f newest_failed_messages=%d newest_failed_count=%d"), Bad, Ms, Newest, NewestCount));
			}

			// tex_fail_read: the same as fail_read for a CPU-readback texture: the newest copy's read fails; the map returns the
			// first copy's texels and logs once that the newest copy failed, counting 1
			GCurrentTest = TEXT("T18Readbacks:tex_fail_read");
			{
				FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("T18Readback"), TexWidth, TexHeight);
				const int32 Newest0 = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				FT18CVars::Set(CVars.FailMapRead, 2);
				RHICmdList.CopyTexture(First, Readback, FRHICopyTextureInfo());
				RHICmdList.CopyTexture(Second, Readback, FRHICopyTextureInfo());
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const int32 Bad = T18FirstBadByte(Map(Readback), TexBytes, 0x31);
				RHICmdList.UnmapStagingSurface(Readback);
				const int32 Newest = UE::WebGPU::WebGPUTestReadbackWarnings(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed) - Newest0;
				const int32 NewestCount = UE::WebGPU::WebGPUTestReadbackWarningCount(UE::WebGPU::EWebGPUReadbackWarning::NewestFailed);
				CVars.Clear();
				Leg(TEXT("tex_fail_read"), Bad == -1 && Newest == 1 && NewestCount == 1,
					FString::Printf(TEXT("first_bad=%d newest_failed_messages=%d newest_failed_count=%d"), Bad, Newest, NewestCount));
			}
		}

		// destroyed_map: a CPU-readback texture released while still mapped takes its staging-surface map with it. Its RHI
		// references come back at the next render pass and the delete runs at the next flush of resources; then no map entry
		// is left for its address, and a new texture of the same size (which may get the same address) maps as a first map
		// (no nested map counted) with its own texels
		GCurrentTest = TEXT("T18Readbacks:destroyed_map");
		if (CVars.Found())
		{
			const int32 Nested0 = UE::WebGPU::WebGPUTestNestedLocks(true);
			FT18CVars::Set(CVars.AllowDoubleLock, 1);   // a nested map is counted, not a failed check
			FTextureRHIRef Old = T18ReadbackTexture(RHICmdList, TEXT("T18Destroyed"), TexWidth, TexHeight);
			RHICmdList.CopyTexture(First, Old, FRHICopyTextureInfo());
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const bool bOldMapped = Map(Old) != nullptr;   // left mapped
			const void* OldAddress = Old.GetReference();
			Old.SafeRelease();
			FTextureRHIRef PassTarget = MakeTarget(RHICmdList, TEXT("T18DestroyedPass"));
			bool bDestroyed = false;
			for (int32 Attempt = 0; Attempt < 20 && !bDestroyed; ++Attempt)
			{
				RHICmdList.SubmitAndBlockUntilGPUIdle();   // the executor hands the RHI's references back
				DrawTriangle(RHICmdList, PassTarget);       // a render pass: the render side drops them
				RHICmdList.SubmitAndBlockUntilGPUIdle(true);   // and deletes what is no longer referenced
				bDestroyed = !UE::WebGPU::WebGPUTestTextureLive(OldAddress);
			}
			bool bEntryLeft = true;
			{
				FScopeLock Lock(&GWebGPURHI->LocksSection);
				bEntryLeft = GWebGPURHI->StagingMaps.Contains(static_cast<FRHITexture*>(const_cast<void*>(OldAddress)));
			}
			FTextureRHIRef New = T18ReadbackTexture(RHICmdList, TEXT("T18Destroyed"), TexWidth, TexHeight);
			RHICmdList.CopyTexture(Second, New, FRHICopyTextureInfo());
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const bool bSameAddress = New.GetReference() == OldAddress;
			const int32 Bad = T18FirstBadByte(Map(New), TexBytes, 0x32);
			RHICmdList.UnmapStagingSurface(New);
			const int32 Nested = UE::WebGPU::WebGPUTestNestedLocks(true) - Nested0;
			CVars.Clear();
			Leg(TEXT("destroyed_map"), bOldMapped && bDestroyed && !bEntryLeft && Bad == -1 && Nested == 0,
				FString::Printf(TEXT("old_mapped=%d old_destroyed=%d entry_left=%d same_address=%d first_bad=%d nested_maps=%d"), bOldMapped, bDestroyed, bEntryLeft,
					bSameAddress, Bad, Nested));
		}

		// readback_only_drain: 64 readback-only submissions (copy to a staging buffer, write a fence, lock with the fence, unlock;
		// no render pass). The references each one hands back to the render side (the copy's source and staging buffer, the
		// map request's, the fence write's) are dropped at the end of each translate chain, so the undrained count stays
		// bounded instead of growing by about 5 a round
		GCurrentTest = TEXT("T18Readbacks:readback_only_drain");
		{
			constexpr int32 Rounds = 64, WarmUp = 4, Bound = 32;
			FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
			FGPUFenceRHIRef Fence = RHICreateGPUFence(TEXT("T18Drain"));
			int32 QueuedMax = 0, QueuedLast = 0;
			for (int32 Round = 0; Round < Rounds; ++Round)
			{
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
				RHICmdList.WriteGPUFence(Fence);
				RHICmdList.LockStagingBuffer(Staging, Fence.GetReference(), 0, SmallWords * 4);
				RHICmdList.UnlockStagingBuffer(Staging);
				RHICmdList.ImmediateFlush(EImmediateFlushType::FlushRHIThread);
				QueuedLast = UE::WebGPU::WebGPUTestDeferredReleasesQueued();
				QueuedMax = Round >= WarmUp ? FMath::Max(QueuedMax, QueuedLast) : QueuedMax;
			}
			Leg(TEXT("readback_only_drain"), QueuedMax <= Bound,
				FString::Printf(TEXT("rounds=%d queued_max=%d queued_last=%d bound=%d"), Rounds, QueuedMax, QueuedLast, Bound));
		}

		// no_alloc: after a warm-up, 100 staging readbacks (copy, wait, lock, unlock) grow no readback array on the issuing
		// thread and free none (the copy reuses the memory the lock gave back)
		GCurrentTest = TEXT("T18Readbacks:no_alloc");
		{
			FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
			uint32 Issued = 0;
			bool bResolved = true;
			auto Round = [&]()
			{
				RHICmdList.CopyToStagingBuffer(Small, Staging, 0, SmallWords * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				bResolved &= T18WaitResolved(T18Landing(Staging), ++Issued);
				RHICmdList.LockStagingBuffer(Staging, nullptr, 0, SmallWords * 4);
				RHICmdList.UnlockStagingBuffer(Staging);
			};
			for (int32 Warm = 0; Warm < 4; ++Warm) { Round(); }
			const int32 Allocs = UE::WebGPU::WebGPUTestReadbackAllocs(), Frees = UE::WebGPU::WebGPUTestReadbackFrees();
			for (int32 Measured = 0; Measured < 100; ++Measured) { Round(); }
			const int32 NewAllocs = UE::WebGPU::WebGPUTestReadbackAllocs() - Allocs, NewFrees = UE::WebGPU::WebGPUTestReadbackFrees() - Frees;
			Leg(TEXT("no_alloc"), bResolved && NewAllocs == 0 && NewFrees == 0, FString::Printf(TEXT("resolved=%d allocs=%d frees=%d"), bResolved, NewAllocs, NewFrees));
		}
#else
		Leg(TEXT("cvars"), true, TEXT("skipped: the test cvars and counters are not in Shipping"));
#endif

		// lone_read: a surface read with nothing else queued; natively only the read's own async count keeps the executor pumping
		// the event its callback waits in. It has its own deadline: with threads a watchdog thread (5 s); without threads (the
		// web's -nothreading; native cannot start the executor without them) the read's measured time is checked after it returns
		GCurrentTest = TEXT("T18Readbacks:lone_read");
		{
			constexpr uint32 Width = 16, Height = 4;
			FTextureRHIRef Texture = T18Texture(RHICmdList, TEXT("T18Lone"), Width, Height, 0x5A);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const bool bThreads = FPlatformProcess::SupportsMultithreading();
			FEvent* ReadDone = bThreads ? FPlatformProcess::GetSynchEventFromPool(true) : nullptr;
			TFuture<void> Watchdog;
			if (bThreads)
			{
				Watchdog = Async(EAsyncExecution::Thread, [ReadDone]()
				{
					if (!ReadDone->Wait(5000))
					{
						LowLevelFatalError(TEXT("WEBGPUHELLO T18 lone_read: the surface read did not return within 5 s"));
					}
				});
			}
			const double Start = FPlatformTime::Seconds();
			TArray<FColor> Pixels;
			RHICmdList.ReadSurfaceData(Texture, FIntRect(0, 0, Width, Height), Pixels, FReadSurfaceDataFlags());
			const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
			if (bThreads)
			{
				ReadDone->Trigger();
				Watchdog.Wait();
				FPlatformProcess::ReturnSynchEventToPool(ReadDone);
			}
			int32 Bad = -1;
			for (int32 Index = 0; Index < Pixels.Num() && Bad < 0; ++Index) { if (Pixels[Index] != FColor(0x5A, 0x5A, 0x5A, 0x5A)) { Bad = Index; } }
			Leg(TEXT("lone_read"), Pixels.Num() == int32(Width * Height) && Bad < 0 && Ms < 5000.0,
				FString::Printf(TEXT("pixels=%d first_bad=%d read_ms=%.1f threads=%d"), Pixels.Num(), Bad, Ms, bThreads));
		}

		Report(TEXT("T18-readback-handover"), bAll, Detail.TrimStart());
	}

	// ------------------------------------------------------------------------------------------------------------------
	// T21 (UE-413060): a copy into a CPU-readback texture lands where the copy put it. RHIMapStagingSurface returns the
	// destination's contents in its own layout (the extent's width and row pitch, in its block layout): the copied region at
	// DestPosition and every texel outside it as the earlier copies left it, as D3D12's readback textures do. Each leg keeps a
	// CPU model of the destination, applies every copy to it and compares every mapped byte with it

	/** Byte Channel of block (X, Y, Z) of T21's pattern Salt (a block is a texel of an uncompressed format) */
	uint8 T21Byte(uint32 X, uint32 Y, uint32 Z, uint32 Channel, uint32 Salt)
	{
		return uint8((X * 7u + Y * 29u + Z * 53u + Channel * 61u + Salt * 101u + (X >> 3) * 17u) & 255u);
	}

	struct FT21Layout
	{
		uint32 Columns = 0, Rows = 0, Images = 1, BlockBytes = 0;
		FT21Layout(EPixelFormat Format, uint32 Width, uint32 Height, uint32 Depth = 1)
		{
			const FPixelFormatInfo& Info = GPixelFormats[Format];
			Columns = FMath::DivideAndRoundUp<uint32>(Width, Info.BlockSizeX);
			Rows = FMath::DivideAndRoundUp<uint32>(Height, Info.BlockSizeY);
			Images = FMath::Max(Depth, 1u);
			BlockBytes = Info.BlockBytes;
		}
		uint32 Pitch() const { return Columns * BlockBytes; }
		uint32 Bytes() const { return Pitch() * Rows * Images; }
	};

	/** A source texture (2D, or 3D when Depth > 1) whose every block is pattern Salt */
	FTextureRHIRef T21Source(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, EPixelFormat Format, uint32 Width, uint32 Height, uint32 Salt, uint32 Depth = 1)
	{
		const FT21Layout Layout(Format, Width, Height, Depth);
		FRHITextureCreateDesc Desc = Depth > 1 ? FRHITextureCreateDesc::Create3D(Name, Width, Height, Depth, Format) : FRHITextureCreateDesc::Create2D(Name, Width, Height, Format);
		Desc.SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::CopySrc);
		FTextureRHIRef Texture = RHICmdList.CreateTexture(Desc);
		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(Layout.Bytes());
		for (uint32 Z = 0; Z < Layout.Images; ++Z)
		{
			for (uint32 Y = 0; Y < Layout.Rows; ++Y)
			{
				for (uint32 X = 0; X < Layout.Columns; ++X)
				{
					for (uint32 Channel = 0; Channel < Layout.BlockBytes; ++Channel)
					{
						Bytes[(Z * Layout.Rows + Y) * Layout.Pitch() + X * Layout.BlockBytes + Channel] = T21Byte(X, Y, Z, Channel, Salt);
					}
				}
			}
		}
		if (Depth > 1)
		{
			RHICmdList.UpdateTexture3D(Texture, 0, FUpdateTextureRegion3D(0, 0, 0, 0, 0, 0, Width, Height, Depth), Layout.Pitch(), Layout.Pitch() * Layout.Rows, Bytes.GetData());
		}
		else
		{
			RHICmdList.UpdateTexture2D(Texture, 0, FUpdateTextureRegion2D(0, 0, 0, 0, Width, Height), Layout.Pitch(), Bytes.GetData());
		}
		return Texture;
	}

	FTextureRHIRef T21Readback(FRHICommandListImmediate& RHICmdList, const TCHAR* Name, EPixelFormat Format, uint32 Width, uint32 Height, uint32 Depth = 1, uint32 ArraySize = 1)
	{
		FRHITextureCreateDesc Desc = Depth > 1 ? FRHITextureCreateDesc::Create3D(Name, Width, Height, Depth, Format)
			: ArraySize > 1 ? FRHITextureCreateDesc::Create2DArray(Name, Width, Height, ArraySize, Format) : FRHITextureCreateDesc::Create2D(Name, Width, Height, Format);
		return RHICmdList.CreateTexture(Desc.SetFlags(ETextureCreateFlags::CPUReadback).SetInitialState(ERHIAccess::CopyDest));
	}

	/** Applies a copy of SizeBlocks blocks of pattern Salt from block SourceBlock to block DestBlock of the model */
	void T21Apply(TArray<uint8>& Model, const FT21Layout& Layout, uint32 Salt, FIntVector SourceBlock, FIntVector DestBlock, FIntVector SizeBlocks)
	{
		for (int32 Z = 0; Z < FMath::Max(SizeBlocks.Z, 1); ++Z)
		{
			for (int32 Y = 0; Y < SizeBlocks.Y; ++Y)
			{
				for (int32 X = 0; X < SizeBlocks.X; ++X)
				{
					for (uint32 Channel = 0; Channel < Layout.BlockBytes; ++Channel)
					{
						Model[((DestBlock.Z + Z) * Layout.Rows + DestBlock.Y + Y) * Layout.Pitch() + (DestBlock.X + X) * Layout.BlockBytes + Channel]
							= T21Byte(SourceBlock.X + X, SourceBlock.Y + Y, SourceBlock.Z + Z, Channel, Salt);
					}
				}
			}
		}
	}

	/** Mapped against the model: empty when equal, else the number of wrong bytes and the first one's block, got and wanted */
	FString T21Compare(const void* Mapped, const TArray<uint8>& Model, const FT21Layout& Layout)
	{
		if (!Mapped)
		{
			return TEXT("null map");
		}
		const uint8* Bytes = static_cast<const uint8*>(Mapped);
		int32 Bad = 0;
		FString First;
		for (int32 Index = 0; Index < Model.Num(); ++Index)
		{
			if (Bytes[Index] != Model[Index])
			{
				if (Bad++ == 0)
				{
					const uint32 Image = uint32(Index) / (Layout.Pitch() * Layout.Rows), InImage = uint32(Index) % (Layout.Pitch() * Layout.Rows);
					First = FString::Printf(TEXT("block(%u,%u,%u)+%u got %02x want %02x"), (InImage % Layout.Pitch()) / Layout.BlockBytes, InImage / Layout.Pitch(), Image,
						(InImage % Layout.Pitch()) % Layout.BlockBytes, Bytes[Index], Model[Index]);
				}
			}
		}
		return Bad == 0 ? FString() : FString::Printf(TEXT("%d bad bytes, first %s"), Bad, *First);
	}

	/** The landed memory a CPU-readback texture holds for copies no map took yet, and in how many entries (0 against an RHI
	 *  without placement) */
	uint64 T21LandedBytes(const FWebGPUReadbackLanding& Landing, int32& Copies)
	{
		uint64 Bytes = 0;
		Copies = 0;
#if defined(WEBGPU_READBACK_PLACEMENT)
		FScopeLock Lock(&const_cast<FWebGPUReadbackLanding&>(Landing).Lock);
		for (const FWebGPUReadbackLanding::FLandedCopy& Landed : Landing.Landed)
		{
			Bytes += uint64(Landed.Bytes.Max());
		}
		Copies = Landing.Landed.Num();
#endif
		return Bytes;
	}

	void T21ReadbackPlacement(FRHICommandListImmediate& RHICmdList)
	{
		FString Detail;
		bool bAll = true;
		auto Leg = [&Detail, &bAll](const TCHAR* Name, const FString& Bad, const FString& Extra = FString())
		{
			Detail += FString::Printf(TEXT(" %s=%s(%s%s%s)"), Name, Bad.IsEmpty() ? TEXT("ok") : TEXT("bad"), *Bad, Bad.IsEmpty() || Extra.IsEmpty() ? TEXT("") : TEXT("; "), *Extra);
			bAll &= Bad.IsEmpty();
			FPlatformMisc::LocalPrint(*FString::Printf(TEXT("WEBGPUHELLO T21 leg %s %s %s %s"), Name, Bad.IsEmpty() ? TEXT("ok") : TEXT("bad"), *Bad, *Extra));
		};
		auto MapCompare = [&RHICmdList](FRHITexture* Readback, const TArray<uint8>& Model, const FT21Layout& Layout, int32 WantWidth, int32 WantHeight) -> FString
		{
			void* Data = nullptr;
			int32 Width = 0, Height = 0;
			RHICmdList.MapStagingSurface(Readback, Data, Width, Height);
			// the bytes are compared only when the map has the size the model has (else they could end before the model's)
			FString Bad = Width == WantWidth && Height == WantHeight ? T21Compare(Data, Model, Layout)
				: FString::Printf(TEXT("mapped %dx%d want %dx%d"), Width, Height, WantWidth, WantHeight);
			RHICmdList.UnmapStagingSurface(Readback);
			return Bad.TrimStart();
		};
		auto Copy = [&RHICmdList](FRHITexture* Source, FRHITexture* Dest, FIntVector Size, FIntVector SourcePosition, FIntVector DestPosition, uint32 DestSlice = 0)
		{
			FRHICopyTextureInfo Info;
			Info.Size = Size;
			Info.SourcePosition = SourcePosition;
			Info.DestPosition = DestPosition;
			Info.DestSliceIndex = DestSlice;
			RHICmdList.CopyTexture(Source, Dest, Info);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
		};
		constexpr uint32 W = 64, H = 4;
		const FT21Layout Rgba(PF_R8G8B8A8, W, H);
		FTextureRHIRef A = T21Source(RHICmdList, TEXT("T21A"), PF_R8G8B8A8, W, H, 1);
		FTextureRHIRef B = T21Source(RHICmdList, TEXT("T21B"), PF_R8G8B8A8, 16, 2, 2);
		FTextureRHIRef C = T21Source(RHICmdList, TEXT("T21C"), PF_R8G8B8A8, 32, 4, 3);

		// place: a full copy of A and a map, then a 16x2 copy of B at (8,1) and a map: B in the rectangle, A elsewhere, the extent's pitch
		GCurrentTest = TEXT("T21ReadbackPlacement:place");
		TArray<uint8> Model;
		Model.SetNumZeroed(Rgba.Bytes());
		FTextureRHIRef Readback = T21Readback(RHICmdList, TEXT("T21Readback"), PF_R8G8B8A8, W, H);
		Copy(A, Readback, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector::ZeroValue);
		T21Apply(Model, Rgba, 1, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(W, H, 1));
		Leg(TEXT("full_a"), MapCompare(Readback, Model, Rgba, W, H));
		Copy(B, Readback, FIntVector(16, 2, 1), FIntVector::ZeroValue, FIntVector(8, 1, 0));
		T21Apply(Model, Rgba, 2, FIntVector::ZeroValue, FIntVector(8, 1, 0), FIntVector(16, 2, 1));
		Leg(TEXT("place_b_at_8_1"), MapCompare(Readback, Model, Rgba, W, H));

		// two_parts: two copies before one map, one of them from a source offset: both land, in order, over what was there
		GCurrentTest = TEXT("T21ReadbackPlacement:two_parts");
		Copy(C, Readback, FIntVector(16, 2, 1), FIntVector(4, 1, 0), FIntVector(40, 2, 0));
		T21Apply(Model, Rgba, 3, FIntVector(4, 1, 0), FIntVector(40, 2, 0), FIntVector(16, 2, 1));
		Copy(B, Readback, FIntVector(12, 1, 1), FIntVector(2, 1, 0), FIntVector(44, 3, 0));
		T21Apply(Model, Rgba, 2, FIntVector(2, 1, 0), FIntVector(44, 3, 0), FIntVector(12, 1, 1));
		Leg(TEXT("two_parts"), MapCompare(Readback, Model, Rgba, W, H));

		// first_partial: the first copy into a new readback texture is a part: the rest is zeros (nothing was copied there)
		GCurrentTest = TEXT("T21ReadbackPlacement:first_partial");
		{
			FTextureRHIRef Fresh = T21Readback(RHICmdList, TEXT("T21Fresh"), PF_R8G8B8A8, W, H);
			TArray<uint8> FreshModel;
			FreshModel.SetNumZeroed(Rgba.Bytes());
			Copy(B, Fresh, FIntVector(16, 2, 1), FIntVector::ZeroValue, FIntVector(24, 2, 0));
			T21Apply(FreshModel, Rgba, 2, FIntVector::ZeroValue, FIntVector(24, 2, 0), FIntVector(16, 2, 1));
			Leg(TEXT("first_partial"), MapCompare(Fresh, FreshModel, Rgba, W, H));
		}

		// many_parts: many parts before one map, the same region again and again, then overlapping ones, then parts after a whole
		// copy: the map shows them all in copy order, and once they resolved the landing holds none of their memory (each part
		// is placed into the contents when it resolves in order)
		GCurrentTest = TEXT("T21ReadbackPlacement:many_parts");
		{
			FTextureRHIRef Many = T21Readback(RHICmdList, TEXT("T21Many"), PF_R8G8B8A8, W, H);
			TArray<uint8> ManyModel;
			ManyModel.SetNumZeroed(Rgba.Bytes());
			uint32 Copies = 0;
			for (uint32 Round = 0; Round < 24; ++Round, ++Copies)
			{
				FRHITexture* From = (Round & 1) ? C.GetReference() : B.GetReference();
				Copy(From, Many, FIntVector(16, 2, 1), FIntVector::ZeroValue, FIntVector(8, 1, 0));
				T21Apply(ManyModel, Rgba, (Round & 1) ? 3 : 2, FIntVector::ZeroValue, FIntVector(8, 1, 0), FIntVector(16, 2, 1));
			}
			for (uint32 Round = 0; Round < 24; ++Round, ++Copies)
			{
				const FIntVector At(int32((Round * 5) % 48), int32(Round % 3), 0);
				Copy(B, Many, FIntVector(16, 2, 1), FIntVector::ZeroValue, At);
				T21Apply(ManyModel, Rgba, 2, FIntVector::ZeroValue, At, FIntVector(16, 2, 1));
			}
			FString Bad;
			const bool bResolved = T18WaitResolved(T18Landing(Many), Copies);
			int32 HeldCopies = 0;
			const uint64 Held = T21LandedBytes(T18Landing(Many), HeldCopies);
			if (!bResolved || Held > 0 || HeldCopies > 0)
			{
				Bad = FString::Printf(TEXT("resolved=%d held=%llu bytes in %d copies"), bResolved, (unsigned long long)Held, HeldCopies);
			}
			Bad += TEXT(" ") + MapCompare(Many, ManyModel, Rgba, W, H);
			Copy(A, Many, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector::ZeroValue);
			T21Apply(ManyModel, Rgba, 1, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(W, H, 1));
			for (uint32 Round = 0; Round < 16; ++Round)
			{
				const FIntVector At(int32((Round * 7) % 40), int32(Round % 4 == 3 ? 2 : Round % 3), 0);
				Copy(C, Many, FIntVector(24, 2, 1), FIntVector(int32(Round % 8), 1, 0), At);
				T21Apply(ManyModel, Rgba, 3, FIntVector(int32(Round % 8), 1, 0), At, FIntVector(24, 2, 1));
			}
			Bad += TEXT(" ") + MapCompare(Many, ManyModel, Rgba, W, H);
			Leg(TEXT("many_parts"), Bad.TrimStartAndEnd());
		}

		// gpu_texture_readback: FRHIGPUTextureReadback reuses its staging texture (sized by the first copy) for a narrower copy
		// at (0,0) (RHIGPUReadback.cpp: one staging texture, whatever the later size); Lock gives the staging texture's pitch
		GCurrentTest = TEXT("T21ReadbackPlacement:gpu_texture_readback");
		{
			FRHIGPUTextureReadback Reader(TEXT("T21GPUTextureReadback"));
			TArray<uint8> ReaderModel;
			ReaderModel.SetNumZeroed(Rgba.Bytes());
			auto LockCompare = [&]() -> FString
			{
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				int32 PitchInPixels = 0, BufferHeight = 0;
				const void* Data = Reader.Lock(PitchInPixels, &BufferHeight);
				FString Bad = T21Compare(Data, ReaderModel, Rgba);
				Reader.Unlock();
				if (PitchInPixels != int32(W) || BufferHeight != int32(H))
				{
					Bad += FString::Printf(TEXT(" pitch %d height %d want %u %u"), PitchInPixels, BufferHeight, W, H);
				}
				return Bad.TrimStart();
			};
			Reader.EnqueueCopy(RHICmdList, A, FIntVector::ZeroValue, 0, FIntVector::ZeroValue);
			T21Apply(ReaderModel, Rgba, 1, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(W, H, 1));
			Leg(TEXT("gpu_readback_full"), LockCompare());
			Reader.EnqueueCopy(RHICmdList, C, FIntVector(3, 1, 0), 0, FIntVector(16, 2, 1));
			T21Apply(ReaderModel, Rgba, 3, FIntVector(3, 1, 0), FIntVector::ZeroValue, FIntVector(16, 2, 1));
			Leg(TEXT("gpu_readback_narrower"), LockCompare());
		}

		// bc1: the same in a block-compressed format (whole blocks: 8 bytes a 4x4 block), a 64x16 texture and a 16x8 copy at (8,4)
		GCurrentTest = TEXT("T21ReadbackPlacement:bc1");
		if (!GPixelFormats[PF_DXT1].Supported)
		{
			Leg(TEXT("bc1"), FString(), TEXT("skipped: no texture-compression-bc"));
		}
		else
		{
			const FT21Layout Bc(PF_DXT1, 64, 16);
			FTextureRHIRef BcA = T21Source(RHICmdList, TEXT("T21BcA"), PF_DXT1, 64, 16, 4);
			FTextureRHIRef BcB = T21Source(RHICmdList, TEXT("T21BcB"), PF_DXT1, 16, 8, 5);
			FTextureRHIRef BcReadback = T21Readback(RHICmdList, TEXT("T21BcReadback"), PF_DXT1, 64, 16);
			TArray<uint8> BcModel;
			BcModel.SetNumZeroed(Bc.Bytes());
			Copy(BcA, BcReadback, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector::ZeroValue);
			T21Apply(BcModel, Bc, 4, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(16, 4, 1));
			Leg(TEXT("bc1_full"), MapCompare(BcReadback, BcModel, Bc, 64, 16));
			Copy(BcB, BcReadback, FIntVector(16, 8, 1), FIntVector::ZeroValue, FIntVector(8, 4, 0));
			T21Apply(BcModel, Bc, 5, FIntVector::ZeroValue, FIntVector(2, 1, 0), FIntVector(4, 2, 1));
			Leg(TEXT("bc1_place_at_8_4"), MapCompare(BcReadback, BcModel, Bc, 64, 16));
		}

		// array_slice: a copy into slice 1 of a two-slice readback texture: the map (slice 0, as D3D12 maps subresource 0) keeps A
		GCurrentTest = TEXT("T21ReadbackPlacement:array_slice");
		{
			FTextureRHIRef ArrayReadback = T21Readback(RHICmdList, TEXT("T21ArrayReadback"), PF_R8G8B8A8, W, H, 1, 2);
			TArray<uint8> ArrayModel;
			ArrayModel.SetNumZeroed(Rgba.Bytes());
			Copy(A, ArrayReadback, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector::ZeroValue);
			T21Apply(ArrayModel, Rgba, 1, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(W, H, 1));
			Copy(B, ArrayReadback, FIntVector(16, 2, 1), FIntVector::ZeroValue, FIntVector(8, 1, 0), 1);
			Leg(TEXT("array_slice1"), MapCompare(ArrayReadback, ArrayModel, Rgba, W, H));
		}

		// volume: a 16x4x3 readback texture (the GPU-copy path), a full copy, then an 8x2 copy into depth slice 2 at (4,1): the map
		// holds every depth slice, BufferHeight rows apart
		GCurrentTest = TEXT("T21ReadbackPlacement:volume");
		{
			const FT21Layout Vol(PF_R8G8B8A8, 16, 4, 3);
			FTextureRHIRef VolA = T21Source(RHICmdList, TEXT("T21VolA"), PF_R8G8B8A8, 16, 4, 6, 3);
			FTextureRHIRef VolReadback = T21Readback(RHICmdList, TEXT("T21VolReadback"), PF_R8G8B8A8, 16, 4, 3);
			TArray<uint8> VolModel;
			VolModel.SetNumZeroed(Vol.Bytes());
			Copy(VolA, VolReadback, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector::ZeroValue);
			T21Apply(VolModel, Vol, 6, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(16, 4, 3));
			Copy(B, VolReadback, FIntVector(8, 2, 1), FIntVector::ZeroValue, FIntVector(4, 1, 2));
			T21Apply(VolModel, Vol, 2, FIntVector::ZeroValue, FIntVector(4, 1, 2), FIntVector(8, 2, 1));
			Leg(TEXT("volume_slice2"), MapCompare(VolReadback, VolModel, Vol, 16, 4));
		}

#if !UE_BUILD_SHIPPING
		// out_of_order: maps that resolve out of order still apply in copy order. A whole copy (generation 1) is held until the
		// two overlapping parts after it (2, 3) have handed over; then a part (4) is held until the part after it (5) has. The
		// map must show 1, then 2, 3 over it; then 4, then 5 over it
		GCurrentTest = TEXT("T21ReadbackPlacement:out_of_order");
		{
			const FT18CVars CVars;
			FTextureRHIRef Ordered = T21Readback(RHICmdList, TEXT("T21Ordered"), PF_R8G8B8A8, W, H);
			TArray<uint8> OrderedModel;
			OrderedModel.SetNumZeroed(Rgba.Bytes());
			FString Bad = CVars.Found() ? FString() : FString(TEXT("an r.WebGPU.Test cvar is missing"));
			if (Bad.IsEmpty())
			{
				int32 HeldBefore = UE::WebGPU::WebGPUTestHeldMapsRun();
				FT18CVars::Set(CVars.Delay, 1);
				Copy(A, Ordered, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector::ZeroValue);
				Copy(B, Ordered, FIntVector(16, 2, 1), FIntVector::ZeroValue, FIntVector(4, 0, 0));
				Copy(C, Ordered, FIntVector(16, 2, 1), FIntVector(8, 2, 0), FIntVector(12, 1, 0));
				const bool bHeldRan = T18WaitHeldRun(HeldBefore) && T18WaitResolved(T18Landing(Ordered), 3);
				T21Apply(OrderedModel, Rgba, 1, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(W, H, 1));
				T21Apply(OrderedModel, Rgba, 2, FIntVector::ZeroValue, FIntVector(4, 0, 0), FIntVector(16, 2, 1));
				T21Apply(OrderedModel, Rgba, 3, FIntVector(8, 2, 0), FIntVector(12, 1, 0), FIntVector(16, 2, 1));
				Bad = MapCompare(Ordered, OrderedModel, Rgba, W, H) + (bHeldRan ? TEXT("") : TEXT(" held hand-over 1 did not run"));
				HeldBefore = UE::WebGPU::WebGPUTestHeldMapsRun();
				FT18CVars::Set(CVars.Delay, 4);
				Copy(C, Ordered, FIntVector(20, 3, 1), FIntVector::ZeroValue, FIntVector(30, 1, 0));
				Copy(B, Ordered, FIntVector(16, 2, 1), FIntVector::ZeroValue, FIntVector(40, 2, 0));
				const bool bHeldRan2 = T18WaitHeldRun(HeldBefore) && T18WaitResolved(T18Landing(Ordered), 5);
				T21Apply(OrderedModel, Rgba, 3, FIntVector::ZeroValue, FIntVector(30, 1, 0), FIntVector(20, 3, 1));
				T21Apply(OrderedModel, Rgba, 2, FIntVector::ZeroValue, FIntVector(40, 2, 0), FIntVector(16, 2, 1));
				Bad += MapCompare(Ordered, OrderedModel, Rgba, W, H) + (bHeldRan2 ? TEXT("") : TEXT(" held hand-over 4 did not run"));
				CVars.Clear();
			}
			Leg(TEXT("out_of_order"), Bad.TrimStartAndEnd());
		}

		// timeout_parts: a map whose wait runs out while an older part is still held takes no newer part (an older copy can still
		// land under it); once the held part resolves, the next map shows both, in copy order
		GCurrentTest = TEXT("T21ReadbackPlacement:timeout_parts");
		{
			const FT18CVars CVars;
			FTextureRHIRef Timed = T21Readback(RHICmdList, TEXT("T21Timed"), PF_R8G8B8A8, W, H);
			TArray<uint8> TimedModel;
			TimedModel.SetNumZeroed(Rgba.Bytes());
			FString Bad = CVars.Found() ? FString() : FString(TEXT("an r.WebGPU.Test cvar is missing"));
			if (Bad.IsEmpty())
			{
				const int32 HeldBefore = UE::WebGPU::WebGPUTestHeldMapsRun();
				const int32 HandOversBefore = UE::WebGPU::WebGPUTestHandOversRun();
				FT18CVars::Set(CVars.Until, 1);
				FT18CVars::Set(CVars.Delay, 1);
				FT18CVars::Set(CVars.TimeoutMs, 50);
				Copy(B, Timed, FIntVector(16, 2, 1), FIntVector::ZeroValue, FIntVector(8, 1, 0));    // generation 1: held
				Copy(C, Timed, FIntVector(16, 2, 1), FIntVector(4, 1, 0), FIntVector(16, 2, 0));    // generation 2: overlaps it, lands
				const bool bHeld = T18WaitHeld() && T18WaitHandOver(HandOversBefore);
				Bad = MapCompare(Timed, TimedModel, Rgba, W, H);   // timed out: nothing resolved in order, so zeros
				FT18CVars::Set(CVars.Until, 0);
				FT18CVars::Set(CVars.TimeoutMs, 0);
				T18ReleaseHeld();
				const bool bResolved = T18WaitResolved(T18Landing(Timed), 2) && T18WaitHeldRun(HeldBefore);
				T21Apply(TimedModel, Rgba, 2, FIntVector::ZeroValue, FIntVector(8, 1, 0), FIntVector(16, 2, 1));
				T21Apply(TimedModel, Rgba, 3, FIntVector(4, 1, 0), FIntVector(16, 2, 0), FIntVector(16, 2, 1));
				Bad += TEXT(" ") + MapCompare(Timed, TimedModel, Rgba, W, H);
				if (!bHeld || !bResolved)
				{
					Bad += FString::Printf(TEXT(" held=%d resolved=%d"), bHeld, bResolved);
				}
				CVars.Clear();
			}
			Leg(TEXT("timeout_parts"), Bad.TrimStartAndEnd());
		}

		// held_many_parts: while an older part is held, the later parts that land wait behind it (one landing entry each, none
		// placed yet); once the held part resolves they are placed after it, and the map shows all, in copy order
		GCurrentTest = TEXT("T21ReadbackPlacement:held_many_parts");
		{
			const FT18CVars CVars;
			FTextureRHIRef Held = T21Readback(RHICmdList, TEXT("T21HeldMany"), PF_R8G8B8A8, W, H);
			TArray<uint8> HeldModel;
			HeldModel.SetNumZeroed(Rgba.Bytes());
			FString Bad = CVars.Found() ? FString() : FString(TEXT("an r.WebGPU.Test cvar is missing"));
			if (Bad.IsEmpty())
			{
				const int32 HeldBefore = UE::WebGPU::WebGPUTestHeldMapsRun();
				FT18CVars::Set(CVars.Until, 1);
				FT18CVars::Set(CVars.Delay, 1);
				Copy(C, Held, FIntVector(24, 3, 1), FIntVector::ZeroValue, FIntVector(20, 0, 0));    // generation 1: held
				T21Apply(HeldModel, Rgba, 3, FIntVector::ZeroValue, FIntVector(20, 0, 0), FIntVector(24, 3, 1));
				constexpr uint32 Parts = 32;
				for (uint32 Round = 0; Round < Parts; ++Round)
				{
					const FIntVector At(int32((Round * 11) % 48), int32(Round % 3), 0);
					Copy(B, Held, FIntVector(16, 2, 1), FIntVector::ZeroValue, At);
					T21Apply(HeldModel, Rgba, 2, FIntVector::ZeroValue, At, FIntVector(16, 2, 1));
				}
				const bool bHeld = T18WaitHeld();
				const bool bLaterResolved = [&Held]()
				{
					const double Until = FPlatformTime::Seconds() + 5.0;
					while (FPlatformTime::Seconds() < Until)
					{
						{
							FScopeLock Lock(&const_cast<FWebGPUReadbackLanding&>(T18Landing(Held)).Lock);
							if (T18Landing(Held).ResolvedEarly.Num() == int32(Parts))
							{
								return true;   // every later part has handed over (each resolved early, behind the held one)
							}
						}
						FPlatformProcess::SleepNoStats(0.001f);
					}
					return false;
				}();
				int32 HeldCopies = 0;
				const uint64 HeldBytes = T21LandedBytes(T18Landing(Held), HeldCopies);
				if (!bHeld || !bLaterResolved || HeldCopies != int32(Parts) || HeldBytes == 0)
				{
					Bad = FString::Printf(TEXT("held=%d later_resolved=%d held %llu bytes in %d copies"), bHeld, bLaterResolved, (unsigned long long)HeldBytes, HeldCopies);
				}
				FT18CVars::Set(CVars.Until, 0);
				T18ReleaseHeld();
				const bool bResolved = T18WaitResolved(T18Landing(Held), Parts + 1) && T18WaitHeldRun(HeldBefore);
				const uint64 LeftBytes = T21LandedBytes(T18Landing(Held), HeldCopies);
				Bad += TEXT(" ") + MapCompare(Held, HeldModel, Rgba, W, H) + (bResolved ? TEXT("") : TEXT(" not resolved"))
					+ (LeftBytes == 0 && HeldCopies == 0 ? FString() : FString::Printf(TEXT(" %d copies left in the landing"), HeldCopies));
				CVars.Clear();
			}
			Leg(TEXT("held_many_parts"), Bad.TrimStartAndEnd());
		}
#endif

		// buffer_readback: FRHIGPUBufferReadback (a staging buffer through the same hand-over) still returns the buffer's bytes
		GCurrentTest = TEXT("T21ReadbackPlacement:buffer_readback");
		{
			constexpr uint32 Words = 256;
			FBufferRHIRef Buffer = T18Source(RHICmdList, TEXT("T21Buffer"), Words, 0x4444u);
			FRHIGPUBufferReadback Reader(TEXT("T21BufferReadback"));
			for (int32 Round = 0; Round < 2; ++Round)
			{
				Reader.EnqueueCopy(RHICmdList, Buffer, Words * 4);
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				const int32 Bad = T18FirstBadWord(Reader.Lock(Words * 4), Words, 0x4444u);
				Reader.Unlock();
				Leg(Round == 0 ? TEXT("buffer_readback") : TEXT("buffer_readback_again"), Bad == -1 ? FString() : FString::Printf(TEXT("first_bad_word=%d"), Bad));
			}
		}

		// perf_full: the common path, a full-size copy at (0,0) of a 1024x1024 RGBA8 texture and its map, 8 times: time per
		// copy+map and the bytes the RHI placed outside the map's own read (none expected on this path)
		GCurrentTest = TEXT("T21ReadbackPlacement:perf_full");
		{
			constexpr uint32 Big = 1024, Rounds = 24;
			const FT21Layout BigLayout(PF_R8G8B8A8, Big, Big);
			FTextureRHIRef BigSource = T21Source(RHICmdList, TEXT("T21Big"), PF_R8G8B8A8, Big, Big, 7);
			FTextureRHIRef BigReadback = T21Readback(RHICmdList, TEXT("T21BigReadback"), PF_R8G8B8A8, Big, Big);
			TArray<uint8> BigModel;
			BigModel.SetNumZeroed(BigLayout.Bytes());
			T21Apply(BigModel, BigLayout, 7, FIntVector::ZeroValue, FIntVector::ZeroValue, FIntVector(Big, Big, 1));
#if defined(WEBGPU_READBACK_PLACEMENT) && !UE_BUILD_SHIPPING
			const int64 PlacedBefore = UE::WebGPU::WebGPUTestReadbackPlacedBytes();
#endif
			double Seconds = 0.0;
			TArray<double> RoundMs;
			FString Bad;
			for (uint32 Round = 0; Round < Rounds; ++Round)
			{
				const double Start = FPlatformTime::Seconds();
				RHICmdList.CopyTexture(BigSource, BigReadback, FRHICopyTextureInfo());
				void* Data = nullptr;
				int32 Width = 0, Height = 0;
				RHICmdList.MapStagingSurface(BigReadback, Data, Width, Height);
				Seconds += FPlatformTime::Seconds() - Start;
				RoundMs.Add((FPlatformTime::Seconds() - Start) * 1000.0);
				if (Round == 0 || Round + 1 == Rounds)
				{
					Bad += T21Compare(Data, BigModel, BigLayout);
				}
				RHICmdList.UnmapStagingSurface(BigReadback);
			}
#if defined(WEBGPU_READBACK_PLACEMENT) && !UE_BUILD_SHIPPING
			const int64 PlacedBytes = UE::WebGPU::WebGPUTestReadbackPlacedBytes() - PlacedBefore;
			const FString Placed = FString::Printf(TEXT("%lld"), (long long)PlacedBytes);
			if (PlacedBytes != 0)
			{
				Bad += FString::Printf(TEXT(" the full-size path placed %lld bytes (want 0: a whole copy moves in)"), (long long)PlacedBytes);
			}
#else
			const FString Placed = TEXT("n/a");
#endif
			RoundMs.Sort();
			Leg(TEXT("perf_full"), Bad.TrimStart(), FString::Printf(TEXT("1024x1024 rgba8 copy+map median %.2f ms min %.2f ms avg %.2f ms over %u, placed_bytes=%s"),
				RoundMs[RoundMs.Num() / 2], RoundMs[0], Seconds * 1000.0 / Rounds, Rounds, *Placed));
		}

		Report(TEXT("T21-readback-placement"), bAll, Detail.TrimStart());
	}

	/**
	 * T20 (-DeferDestroyOffExecutorTest, not in the default set; a death run where checks are on: Debug, Development): a real
	 * buffer handle passed to WebGPUDeferDestroy from this thread, not the executor. The executor-thread check must stop the
	 * program there, with its message ("WebGPUDeferDestroy called off the executor thread") in the log; the test's line after
	 * the call is never reached. Where checks are compiled out it reports a skip and calls nothing off the executor
	 */
	void T20DeferDestroyOffExecutor()
	{
#if !DO_CHECK
		Report(TEXT("T20-defer-destroy-off-executor"), true, TEXT("skipped: checks are compiled out"));
#else
		WGPUBuffer Buffer = nullptr;
		GWebGPUExecutor.EnqueueAndWait([&Buffer]()
		{
			WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
			Desc.size = 256;
			Desc.usage = WGPUBufferUsage_CopyDst;
			Buffer = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
		});
		FPlatformMisc::LocalPrint(TEXT("WEBGPUHELLO T20 WebGPUDeferDestroy of a real buffer from the test thread: the executor-thread check must stop the program"));
		GLog->Flush();
		WebGPUDeferDestroy(Buffer);
		Report(TEXT("T20-defer-destroy-off-executor"), false, TEXT("the call returned: no executor-thread check stopped it"));
#endif
	}

	// The frame loop's window (native only: a viewport presents into a window; the web presents into the page's canvas), and
	// its message pump. Defined at the end of the file, after the Windows headers
#if PLATFORM_WINDOWS
	void* CreateFrameLoopWindow(uint32 Width, uint32 Height);
	void PumpFrameLoopWindow();
#endif

	/**
	 * -frameloop=<frames> (not in the default set; default 600 frames): reports the numbers a paired base-against-change
	 * comparison of native pacing reads (it decides nothing but that every readback resolved). Presents the frames into a
	 * 512x512 viewport (natively a window placed off-screen; on the web the page's canvas), and each frame issues one
	 * staging-buffer readback and one CPU-readback-texture readback and polls both, with no blocking wait. One line per frame
	 * (WEBGPUHELLO frameloop frame=...): frames in flight (submitted minus GPU-completed), the readbacks that resolved that frame
	 * and their latency in frames (issue to the first frame whose poll sees them resolved), the time in EndDrawingViewport (the
	 * frames-in-flight wait), this frame's mean submit-to-callback time of the readback maps and mean present-to-work-done time
	 * in ms, the executor's busy time, its wgpuInstanceProcessEvents calls (count, time) and the staging buffers created while
	 * the previous one was still mapping. Then a summary line, which adds each map callback's wait for its pump (bounded by the
	 * time since the previous pump started) and the staging map-read buffers created, destroyed and live (count and bytes, the
	 * loop's maximum and at its end), and a test line (pass: every readback resolved). With
	 * -frameloopload, a producer thread keeps the executor's queue non-empty for the whole loop (closures of about 50 us, at
	 * most 64 queued), so a native drain does not end by itself
	 */
	void FrameLoop(FRHICommandListImmediate& RHICmdList, int32 Frames)
	{
		constexpr uint32 Size = 512, Words = 64, TexWidth = 64, TexHeight = 4;
		const bool bLoad = FParse::Param(FCommandLine::Get(), TEXT("frameloopload"));
		void* Window = nullptr;
#if PLATFORM_WINDOWS
		Window = CreateFrameLoopWindow(Size, Size);
#endif
		FViewportRHIRef Viewport = RHICreateViewport(Window, Size, Size, false, PF_B8G8R8A8);
		const FWebGPUViewport* WebViewport = static_cast<const FWebGPUViewport*>(Viewport.GetReference());
		FBufferRHIRef Source = T18Source(RHICmdList, TEXT("FrameLoopSource"), Words, 0x3333u);
		FTextureRHIRef SourceTexture = T18Texture(RHICmdList, TEXT("FrameLoopTexture"), TexWidth, TexHeight, 0x44);
		FStagingBufferRHIRef Staging = RHICreateStagingBuffer();
		FTextureRHIRef Readback = T18ReadbackTexture(RHICmdList, TEXT("FrameLoopReadback"), TexWidth, TexHeight);
		const FWebGPUReadbackLanding& StagingLanding = T18Landing(Staging);
		const FWebGPUReadbackLanding& TextureLanding = T18Landing(Readback);
		RHICmdList.SubmitAndBlockUntilGPUIdle();

		std::atomic<bool> bStopProducer{false};
		std::atomic<int32> Queued{0};
		TFuture<void> Producer;
		if (bLoad && FPlatformProcess::SupportsMultithreading())
		{
			Producer = Async(EAsyncExecution::Thread, [&bStopProducer, &Queued]()
			{
				while (!bStopProducer.load())
				{
					if (Queued.load() < 64)
					{
						Queued.fetch_add(1);
						GWebGPUExecutor.Enqueue([&Queued]()
						{
							const double Until = FPlatformTime::Seconds() + 50.0e-6;
							while (FPlatformTime::Seconds() < Until) {}
							Queued.fetch_sub(1);
						});
					}
					else
					{
						FPlatformProcess::YieldThread();
					}
				}
			});
		}

		struct FPending { uint32 Generation; int32 Frame; };
		TArray<FPending> StagingPending, TexturePending;
		TArray<double> EndDrawingUs, StagingLatency, TextureLatency, InFlight;
		// The RHI's pacing counters (FWebGPUWaitStats, not in Shipping, where they print as n/a; read by a paired comparison, nothing gates on them) and the executor's busy time
		struct FCounters
		{
			uint64 MapCount = 0, MapUs = 0, DoneCount = 0, DoneUs = 0, Pumps = 0, PumpUs = 0, PumpsInDrain = 0, NewBuffers = 0, BusyUs = 0;
			uint64 WaitCount = 0, WaitUs = 0, Created = 0, Destroyed = 0;
			int64 LiveBytes = 0;
			static FCounters Read()
			{
				FCounters C;
#if !UE_BUILD_SHIPPING
				C.MapCount = GWebGPUWaitStats.MapCount.load(); C.MapUs = GWebGPUWaitStats.MapSumMicros.load();
				C.DoneCount = GWebGPUWaitStats.DoneTotalCount.load(); C.DoneUs = GWebGPUWaitStats.DoneTotalMicros.load();
				C.Pumps = GWebGPUWaitStats.PumpCount.load(); C.PumpUs = GWebGPUWaitStats.PumpMicros.load();
				C.PumpsInDrain = GWebGPUWaitStats.PumpInDrainCount.load();
				C.NewBuffers = GWebGPUWaitStats.StagingBuffersWhileMapping.load();
				C.WaitCount = GWebGPUWaitStats.CallbackWaitCount.load(); C.WaitUs = GWebGPUWaitStats.CallbackWaitSumMicros.load();
				C.Created = GWebGPUWaitStats.StagingBuffersCreated.load(); C.Destroyed = GWebGPUWaitStats.StagingBuffersDestroyed.load();
				C.LiveBytes = GWebGPUWaitStats.StagingLiveBytes.load();
#endif
				C.BusyUs = GWebGPUWaitStats.ExecutorBusyTotalMicros.load();
				return C;
			}
		};
		const FCounters FirstCounters = FCounters::Read();
		FCounters Last = FirstCounters;
		uint64 LiveMax = 0;
		int64 LiveBytesMax = 0;
		uint32 StagingIssued = StagingLanding.Issued.load(), TextureIssued = TextureLanding.Issued.load();
		const double LoopStart = FPlatformTime::Seconds();
		auto Poll = [](const FWebGPUReadbackLanding& Landing, TArray<FPending>& Pending, TArray<double>& Latency, int32 Frame, double& OutSum) -> int32
		{
			int32 Resolved = 0;
			const uint32 Through = Landing.ResolvedThrough.load();
			while (Pending.Num() > 0 && Pending[0].Generation <= Through)
			{
				Latency.Add(double(Frame - Pending[0].Frame));
				OutSum += double(Frame - Pending[0].Frame);
				Pending.RemoveAt(0, EAllowShrinking::No);
				++Resolved;
			}
			return Resolved;
		};
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
#if PLATFORM_WINDOWS
			PumpFrameLoopWindow();
#endif
			FTextureRHIRef BackBuffer = RHIGetViewportBackBuffer(Viewport);
			DrawTriangle(RHICmdList, BackBuffer);
			RHICmdList.CopyToStagingBuffer(Source, Staging, 0, Words * 4);
			RHICmdList.CopyTexture(SourceTexture, Readback, FRHICopyTextureInfo());
			const double EndStart = FPlatformTime::Seconds();
			RHICmdList.EndDrawingViewport(Viewport, FRHIPresentArgs(uint64(Frame), true, false));
			const double EndUs = (FPlatformTime::Seconds() - EndStart) * 1.0e6;
			GWebGPUExecutor.Enqueue([]() { GWebGPUWaitStats.MarkFrame(); });   // the executor's busy time up to this frame's end
			for (const uint32 Now = StagingLanding.Issued.load(); StagingIssued < Now;) { StagingPending.Add({ ++StagingIssued, Frame }); }
			for (const uint32 Now = TextureLanding.Issued.load(); TextureIssued < Now;) { TexturePending.Add({ ++TextureIssued, Frame }); }
			double StagingSum = 0.0, TextureSum = 0.0;
			const int32 StagingDone = Poll(StagingLanding, StagingPending, StagingLatency, Frame, StagingSum);
			const int32 TextureDone = Poll(TextureLanding, TexturePending, TextureLatency, Frame, TextureSum);
			const uint64 Submitted = WebViewport->FramesSubmitted.load(), Completed = WebViewport->FramesCompleted->load();
			const uint64 Flight = Submitted > Completed ? Submitted - Completed : 0;
			const FCounters Now = FCounters::Read();
			auto Mean = [](uint64 Sum, uint64 Count) { return Count ? double(Sum) / 1000.0 / double(Count) : -1.0; };
#if !UE_BUILD_SHIPPING
			const FString Gate = FString::Printf(TEXT("map_ms=%.3f done_ms=%.3f pumps=%llu pump_us=%llu staging_new_buffers=%llu"),
				Mean(Now.MapUs - Last.MapUs, Now.MapCount - Last.MapCount), Mean(Now.DoneUs - Last.DoneUs, Now.DoneCount - Last.DoneCount),
				(unsigned long long)(Now.Pumps - Last.Pumps), (unsigned long long)(Now.PumpUs - Last.PumpUs), (unsigned long long)(Now.NewBuffers - FirstCounters.NewBuffers));
#else
			const FString Gate = TEXT("map_ms=n/a done_ms=n/a pumps=n/a pump_us=n/a staging_new_buffers=n/a");
#endif
			const FString Line = FString::Printf(TEXT("WEBGPUHELLO frameloop frame=%d in_flight=%llu staging_resolved=%d staging_latency_frames=%.2f texture_resolved=%d texture_latency_frames=%.2f end_drawing_us=%.0f executor_busy_us=%llu %s"),
				Frame, (unsigned long long)Flight, StagingDone, StagingDone ? StagingSum / StagingDone : -1.0, TextureDone, TextureDone ? TextureSum / TextureDone : -1.0, EndUs,
				(unsigned long long)(Now.BusyUs - Last.BusyUs), *Gate);
			FPlatformMisc::LocalPrint(*Line);
			UE_LOGF(LogWebGPUHello, Display, "%ls", *Line);
			EndDrawingUs.Add(EndUs);
			InFlight.Add(double(Flight));
			LiveMax = FMath::Max(LiveMax, Now.Created - Now.Destroyed);
			LiveBytesMax = FMath::Max(LiveBytesMax, Now.LiveBytes);
			Last = Now;
		}
		const double LoopSeconds = FPlatformTime::Seconds() - LoopStart;
		bStopProducer.store(true);
		if (Producer.IsValid())
		{
			Producer.Wait();
		}
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		GWebGPUExecutor.EnqueueAndWait([]() {});   // every producer closure queued before this has run
		// what was still in flight resolves now (latency counted at the loop's last frame + 1)
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		while ((StagingLanding.ResolvedThrough.load() < StagingIssued || TextureLanding.ResolvedThrough.load() < TextureIssued) && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::SleepNoStats(0.001f);
		}
		double Unused = 0.0;
		Poll(StagingLanding, StagingPending, StagingLatency, Frames, Unused);
		Poll(TextureLanding, TexturePending, TextureLatency, Frames, Unused);
		auto Average = [](const TArray<double>& Values) { double Sum = 0.0; for (double Value : Values) { Sum += Value; } return Values.Num() ? Sum / Values.Num() : -1.0; };
		auto Percentile = [](TArray<double> Values, double At) { if (Values.Num() == 0) { return -1.0; } Values.Sort(); return Values[FMath::Min(Values.Num() - 1, int32(At * Values.Num()))]; };
#if !UE_BUILD_SHIPPING
		const FCounters End = FCounters::Read();
		const FString GateSummary = FString::Printf(TEXT("map_ms_mean=%.3f map_ms_max_all=%.3f pumps_per_frame=%.2f pumps_in_drain=%llu pumps_in_drain_per_frame=%.2f pump_us_per_frame=%.1f staging_new_buffers=%llu"),
			End.MapCount > FirstCounters.MapCount ? double(End.MapUs - FirstCounters.MapUs) / 1000.0 / double(End.MapCount - FirstCounters.MapCount) : -1.0,
			double(GWebGPUWaitStats.MapMaxMicros.load()) / 1000.0, Frames ? double(Last.Pumps - FirstCounters.Pumps) / Frames : 0.0,
			(unsigned long long)(Last.PumpsInDrain - FirstCounters.PumpsInDrain), Frames ? double(Last.PumpsInDrain - FirstCounters.PumpsInDrain) / Frames : 0.0,
			Frames ? double(Last.PumpUs - FirstCounters.PumpUs) / Frames : 0.0, (unsigned long long)(End.NewBuffers - FirstCounters.NewBuffers))
			+ FString::Printf(TEXT(" callback_wait_ms_mean=%.3f callback_wait_ms_max_all=%.3f staging_buffers_created=%llu staging_buffers_destroyed=%llu staging_live_max=%llu staging_live_end=%llu staging_live_bytes_max=%lld staging_live_bytes_end=%lld"),
			End.WaitCount > FirstCounters.WaitCount ? double(End.WaitUs - FirstCounters.WaitUs) / 1000.0 / double(End.WaitCount - FirstCounters.WaitCount) : -1.0,
			double(GWebGPUWaitStats.CallbackWaitMaxMicros.load()) / 1000.0, (unsigned long long)(End.Created - FirstCounters.Created),
			(unsigned long long)(End.Destroyed - FirstCounters.Destroyed), (unsigned long long)LiveMax, (unsigned long long)(End.Created - End.Destroyed),
			(long long)LiveBytesMax, (long long)End.LiveBytes);
#else
		const FString GateSummary = TEXT("map_ms_mean=n/a map_ms_max_all=n/a pumps_per_frame=n/a pumps_in_drain=n/a pumps_in_drain_per_frame=n/a pump_us_per_frame=n/a staging_new_buffers=n/a")
			TEXT(" callback_wait_ms_mean=n/a callback_wait_ms_max_all=n/a staging_buffers_created=n/a staging_buffers_destroyed=n/a staging_live_max=n/a")
			TEXT(" staging_live_end=n/a staging_live_bytes_max=n/a staging_live_bytes_end=n/a");
#endif
		// the verdict: every readback resolved (the numbers are for the paired comparison, never bounds here)
		const int32 Unresolved = StagingPending.Num() + TexturePending.Num();
		const FString Summary = FString::Printf(TEXT("frames=%d load=%d load_asked=%d seconds=%.2f adapter=%s in_flight_mean=%.2f in_flight_max=%.0f end_drawing_us_p50=%.0f end_drawing_us_p99=%.0f staging_latency_frames_mean=%.2f staging_latency_frames_max=%.0f texture_latency_frames_mean=%.2f texture_latency_frames_max=%.0f executor_busy_us_per_frame=%.0f %s unresolved=%d"),
			Frames, Producer.IsValid(), bLoad, LoopSeconds, *GRHIAdapterName, Average(InFlight), Percentile(InFlight, 1.0), Percentile(EndDrawingUs, 0.5),
			Percentile(EndDrawingUs, 0.99), Average(StagingLatency), Percentile(StagingLatency, 1.0), Average(TextureLatency), Percentile(TextureLatency, 1.0),
			Frames ? double(Last.BusyUs - FirstCounters.BusyUs) / Frames : 0.0, *GateSummary, Unresolved);
		Report(TEXT("frameloop"), Frames > 0 && Unresolved == 0, Summary);
		// the window stays until the program exits: the viewport's surface is released later, on the executor
	}

	/**
	 * T17 (-FailCreateBufferTest=<case>, not in the default set): one RHI operation in which a buffer mapped at creation cannot
	 * be created, as when the browser cannot allocate its mapping. The program must stop there with an out-of-memory error that
	 * names the size this test prints, and record nothing with the missing buffer: the test's line after the operation is never
	 * reached. Cases, each with its own size:
	 * - write: a 1004-byte unlock written in the command buffer's order (WebGPUCreateBufferWithData, 1004 bytes);
	 * - bufferclear: a non-zero UAV clear of a 1 MiB buffer (WebGPUCreateBufferWithPattern, 1048576 bytes);
	 * - textureclear: a non-zero UAV clear of a 100x7 RGBA8 texture (the pattern helper by rows: 512 x 7 = 3584 bytes);
	 * - twinclear: a non-zero UAV clear of a 4000-byte R8_UINT buffer, through its expanded twin: the twin's expand parameters
	 *   (WebGPUCreateBufferWithData, 32 bytes) are the first create, the twin's pattern (16000 bytes) the second, the pack
	 *   parameters (64 bytes) the third.
	 * The failure comes from r.WebGPU.Test.FailMappedCreate, set to -FailCreateBufferNth=<n> (default 1) right before the
	 * operation, natively and on the web; or, with -FailCreateBufferVia=page, from the page's own createBuffer, which
	 * Build/Tools/web/fault_createbuffer.js makes throw the browser's RangeError for the size in the page's query
	 */
	void T17FailCreateBuffer(FRHICommandListImmediate& RHICmdList, const FString& Case)
	{
		int32 Nth = 1;
		FParse::Value(FCommandLine::Get(), TEXT("FailCreateBufferNth="), Nth);
		FString Via = TEXT("cvar");
		FParse::Value(FCommandLine::Get(), TEXT("FailCreateBufferVia="), Via);
		if (Via != TEXT("cvar") && Via != TEXT("page"))
		{
			Report(TEXT("T17-fail-create-buffer"), false, FString::Printf(TEXT("case=%s: -FailCreateBufferVia must be cvar or page (got %s)"), *Case, *Via));
			return;
		}
		const bool bViaCVar = Via == TEXT("cvar");
		const int32 MaxNth = Case == TEXT("twinclear") ? 3 : 1;   // the mapped-at-creation creates the case's operation makes
		if (Nth < 1 || Nth > MaxNth)
		{
			Report(TEXT("T17-fail-create-buffer"), false, FString::Printf(TEXT("case=%s: -FailCreateBufferNth must be 1 to %d (got %d)"), *Case, MaxNth, Nth));
			return;
		}
		IConsoleVariable* FailCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.FailMappedCreate"));
		if (bViaCVar && !FailCVar)
		{
			Report(TEXT("T17-fail-create-buffer"), false, FString::Printf(TEXT("case=%s no r.WebGPU.Test.FailMappedCreate (Shipping?)"), *Case));
			return;
		}
		const uint32 TwinSizes[3] = { 32, 16000, 64 };
		uint64 Expect = 0;
		TFunction<void()> Operation;
		FBufferRHIRef Buffer;
		FTextureRHIRef Texture;
		FUnorderedAccessViewRHIRef UAV, OpenerUAV;
		if (Case == TEXT("write"))
		{
			constexpr uint32 Words = 251;
			Expect = Words * 4;
			Buffer = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T17Written"), Words)
				.AddUsage(BUF_ShaderResource).SetInitialState(ERHIAccess::SRVCompute));
			FBufferRHIRef Opener = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T17Opener"), 64)
				.AddUsage(BUF_ShaderResource | BUF_UnorderedAccess).SetInitialState(ERHIAccess::UAVCompute));
			OpenerUAV = RHICmdList.CreateUnorderedAccessView(Opener, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Opener));
			// a zero clear opens the command buffer (a clearBuffer: nothing mapped), so the unlock is written in its order
			FRHIBuffer* Written = Buffer.GetReference();
			Operation = [&RHICmdList, Written, &OpenerUAV]()
			{
				RHICmdList.ClearUAVUint(OpenerUAV, FUintVector4(0, 0, 0, 0));
				RHICmdList.EnqueueLambda(TEXT("T17Write"), [Written](FRHICommandListBase& InRHICmdList)
				{
					uint32* Fill = static_cast<uint32*>(GDynamicRHI->RHILockBuffer(InRHICmdList, Written, 0, Words * 4, RLM_WriteOnly));
					for (uint32 Word = 0; Fill && Word < Words; ++Word)
					{
						Fill[Word] = 0x5A5A5A5Au;
					}
					GDynamicRHI->RHIUnlockBuffer(InRHICmdList, Written);
				});
			};
		}
		else if (Case == TEXT("bufferclear"))
		{
			constexpr uint32 Words = (1u << 20) / 4;
			Expect = Words * 4;
			Buffer = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T17Cleared"), Words)
				.AddUsage(BUF_ShaderResource | BUF_UnorderedAccess).SetInitialState(ERHIAccess::UAVCompute));
			UAV = RHICmdList.CreateUnorderedAccessView(Buffer, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Buffer));
			Operation = [&RHICmdList, &UAV]() { RHICmdList.ClearUAVUint(UAV, FUintVector4(0x11223344u, 0x11223344u, 0x11223344u, 0x11223344u)); };
		}
		else if (Case == TEXT("textureclear"))
		{
			Expect = 512 * 7;
			Texture = RHICmdList.CreateTexture(FRHITextureCreateDesc::Create2D(TEXT("T17Texture"), 100, 7, PF_R8G8B8A8)
				.SetFlags(ETextureCreateFlags::UAV | ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::UAVCompute));
			UAV = RHICmdList.CreateUnorderedAccessView(Texture, FRHIViewDesc::CreateTextureUAV().SetDimensionFromTexture(Texture));
			Operation = [&RHICmdList, &UAV]() { RHICmdList.ClearUAVFloat(UAV, FVector4f(0.2f, 0.4f, 0.6f, 0.8f)); };
		}
		else if (Case == TEXT("twinclear"))
		{
			Expect = TwinSizes[Nth - 1];
			Buffer = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateVertex(TEXT("T17Narrow"), 4000)
				.AddUsage(BUF_ShaderResource | BUF_UnorderedAccess).SetInitialState(ERHIAccess::UAVCompute));
			UAV = RHICmdList.CreateUnorderedAccessView(Buffer, FRHIViewDesc::CreateBufferUAV()
				.SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_R8_UINT));
			Operation = [&RHICmdList, &UAV]() { RHICmdList.ClearUAVUint(UAV, FUintVector4(7, 7, 7, 7)); };
		}
		else
		{
			Report(TEXT("T17-fail-create-buffer"), false, FString::Printf(TEXT("unknown case %s"), *Case));
			return;
		}
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		if (bViaCVar)
		{
			FailCVar->Set(Nth, ECVF_SetByCode);
		}
		// the page route's failing create is picked by the page's query alone (its FAULT line names the size)
		const FString Armed = bViaCVar
			? FString::Printf(TEXT("WEBGPUHELLO T17 armed case=%s via=cvar nth=%d expect_bytes=%llu"), *Case, Nth, Expect)
			: FString::Printf(TEXT("WEBGPUHELLO T17 armed case=%s via=page expect_bytes=page-query"), *Case);
		FPlatformMisc::LocalPrint(*Armed);
		UE_LOGF(LogWebGPUHello, Display, "%ls", *Armed);
		GLog->Flush();
		Operation();
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		if (bViaCVar)
		{
			FailCVar->Set(0, ECVF_SetByCode);   // disarmed: the operation is over (the run ends after T17 anyway)
		}
		Report(TEXT("T17-fail-create-buffer"), false, FString::Printf(TEXT("case=%s via=%s: the operation returned"), *Case, *Via));
	}

	const char* CSPoison = R"WGSL(
@group(0) @binding(0) var<storage, read_write> Data : array<u32>;
@compute @workgroup_size(64) fn main(@builtin(global_invocation_id) Id : vec3u) {
	if (Id.x < arrayLength(&Data)) { Data[Id.x] = 0xBADu; }
})WGSL";

	/**
	 * T25 (-PipelineInternalErrorTest=render|compute, web only, not in the default set; UE-413264): a pipeline whose synchronous
	 * creation reports an internal error (r.WebGPU.Test.PipelineInternalError picks the creation; the page's create call returns
	 * an invalid pipeline and the error goes where a browser sends it) must not stay cached and bound. Each of -PipelineInternalErrorFrames=<n>
	 * frames (default 6) records, in one submission, a pass that uses the failed pipeline (render: a triangle with an additive
	 * blend, a pipeline of its own; compute: a dispatch of its own kernel) and then a witness pass (a triangle in this frame's
	 * colour, red and green in turn, on black; blue before the first), and reads the witness back. A submission that sets an invalid pipeline is invalid as a
	 * whole, so a lost witness is a frame the failed pipeline poisoned. Frame 0 may be lost: its pipeline is set before the
	 * creation's error scopes answer. Every later frame must keep its witness and raise no WebGPU error
	 */
	void T25PipelineInternalError(FRHICommandListImmediate& RHICmdList, const FString& Case)
	{
		const TCHAR* Name = TEXT("T25-pipeline-internal-error");
		if (Case != TEXT("render") && Case != TEXT("compute"))
		{
			Report(Name, false, FString::Printf(TEXT("unknown case %s (render or compute)"), *Case));
			return;
		}
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WebGPU.Test.PipelineInternalError"));
		if (!CVar)
		{
			Report(Name, false, TEXT("no r.WebGPU.Test.PipelineInternalError (Shipping?)"));
			return;
		}
		int32 Frames = 6;
		FParse::Value(FCommandLine::Get(), TEXT("PipelineInternalErrorFrames="), Frames);
		Frames = FMath::Clamp(Frames, 2, 600);
		const bool bCompute = Case == TEXT("compute");
		FTextureRHIRef Witness = MakeTarget(RHICmdList, TEXT("T25Witness"));
		FTextureRHIRef Poisoned = MakeTarget(RHICmdList, TEXT("T25Poisoned"));
		const FVector3f Vertices[3] = { FVector3f(-0.5f, -0.5f, 0.5f), FVector3f(0.0f, 0.5f, 0.5f), FVector3f(0.5f, -0.5f, 0.5f) };
		FBufferRHIRef VB = MakeVertices(RHICmdList, Vertices);
		FComputeShaderRHIRef PoisonCS = MakeShader<FComputeShaderRHIRef>(EWebGPUShaderStage::Compute, CSPoison, { StorageBinding(0, 0, 0) });
		FBufferRHIRef PoisonBuffer = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T25Poison"), 256)
			.AddUsage(BUF_UnorderedAccess | BUF_ShaderResource).SetInitialState(ERHIAccess::UAVCompute));
		FUnorderedAccessViewRHIRef PoisonUAV = RHICmdList.CreateUnorderedAccessView(PoisonBuffer, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(PoisonBuffer));
		// red and green for the frames in turn; blue for the warm-up, so a witness no frame drew never matches
		const FLinearColor Colors[3] = { FLinearColor(1, 0, 0, 1), FLinearColor(0, 1, 0, 1), FLinearColor(0, 0, 1, 1) };
		auto WitnessPass = [&](int32 ColorIndex)
		{
			FRHIRenderPassInfo Pass(Witness, ERenderTargetActions::Clear_Store);
			RHICmdList.BeginRenderPass(Pass, TEXT("T25Witness"));
			SetColorPipeline(RHICmdList, Witness);
			SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), Colors[ColorIndex]);
			RHICmdList.SetStreamSource(0, VB, 0);
			RHICmdList.DrawPrimitive(0, 1, 1);
			RHICmdList.EndRenderPass();
		};
		auto PoisonedWork = [&]()
		{
			if (bCompute)
			{
				SetComputePipelineState(RHICmdList, PoisonCS.GetReference());
				FRHIBatchedShaderParameters& Parameters = RHICmdList.GetScratchShaderParameters();
				Parameters.SetUAVParameter(0, PoisonUAV);
				RHICmdList.SetBatchedShaderParameters(PoisonCS.GetReference(), Parameters);
				RHICmdList.DispatchComputeShader(4, 1, 1);
				return;
			}
			FRHIRenderPassInfo Pass(Poisoned, ERenderTargetActions::Clear_Store);
			RHICmdList.BeginRenderPass(Pass, TEXT("T25Poisoned"));
			FGraphicsPipelineStateInitializer Init;
			RHICmdList.ApplyCachedRenderTargets(Init);
			Init.BoundShaderState.VertexDeclarationRHI = GShaders.Float3;
			Init.BoundShaderState.VertexShaderRHI = GShaders.Positions;
			Init.BoundShaderState.PixelShaderRHI = GShaders.Color;
			Init.BlendState = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_One>::GetRHI();   // a pipeline no other draw here makes
			Init.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			Init.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
			Init.PrimitiveType = PT_TriangleList;
			SetGraphicsPipelineState(RHICmdList, Init, 0);
			SetGlobals(RHICmdList, FVector4f(0, 0, 0, 1), FLinearColor(1, 1, 1, 1));
			RHICmdList.SetStreamSource(0, VB, 0);
			RHICmdList.DrawPrimitive(0, 1, 1);
			RHICmdList.EndRenderPass();
		};
		// The witness's pipeline first, before the hook is armed: the next synchronous creation is then the failed one
		WitnessPass(2);
		const FColor Warm = At(Read(RHICmdList, Witness), 128, 128);
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		CVar->Set(1, ECVF_SetByCode);
		const int32 ErrorsBefore = GWebGPUErrorCount.load();
		const FString Armed = FString::Printf(TEXT("WEBGPUHELLO T25 armed case=%s frames=%d warm_witness=%s"), *Case, Frames, *ColorText(Warm));
		FPlatformMisc::LocalPrint(*Armed);
		UE_LOGF(LogWebGPUHello, Display, "%ls", *Armed);
		int32 Lost = 0, LostAfterFirst = 0, ErrorsAfterFirst = 0;
		int32 ErrorsAtFirst = ErrorsBefore;
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			PoisonedWork();
			WitnessPass(Frame & 1);
			const TArray<FColor> Pixels = Read(RHICmdList, Witness);   // submits both passes as one command buffer, waits for the GPU
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			const FColor Center = At(Pixels, 128, 128), Corner = At(Pixels, 5, 5);
			const bool bKept = Near(Center, Colors[Frame & 1].ToFColor(false)) && Near(Corner, FColor(0, 0, 0, 255));
			const int32 Errors = GWebGPUErrorCount.load();
			FPlatformMisc::LocalPrint(*FString::Printf(TEXT("WEBGPUHELLO T25 frame %d witness %s center %s corner %s webgpu_errors_so_far %d"), Frame,
				bKept ? TEXT("kept") : TEXT("LOST"), *ColorText(Center), *ColorText(Corner), Errors - ErrorsBefore));
			Lost += bKept ? 0 : 1;
			if (Frame == 0)
			{
				ErrorsAtFirst = Errors;
			}
			else
			{
				LostAfterFirst += bKept ? 0 : 1;
			}
		}
		ErrorsAfterFirst = GWebGPUErrorCount.load() - ErrorsAtFirst;
		CVar->Set(0, ECVF_SetByCode);
		Report(Name, LostAfterFirst == 0 && ErrorsAfterFirst == 0, FString::Printf(TEXT("case=%s frames=%d lost=%d lost_after_frame0=%d webgpu_errors_frame0=%d webgpu_errors_after_frame0=%d"),
			*Case, Frames, Lost, LostAfterFirst, ErrorsAtFirst - ErrorsBefore, ErrorsAfterFirst));
	}

#if !PLATFORM_WASM
	/**
	 * -DawnMappedCreateProbe (native only, not a test: it prints what this Dawn build does): a buffer mapped at creation of
	 * 1 << 50 bytes, past every adapter's maxBufferSize, created directly on the executor. Prints buffer=0 when Dawn returns no
	 * buffer (the case the RHI stops on), else buffer=1 and whether that buffer has a mapping
	 */
	void DawnMappedCreateProbe()
	{
		constexpr uint64 Bytes = 1ull << 50;
		bool bBuffer = false, bMapping = false;
		GWebGPUExecutor.EnqueueAndWait([&bBuffer, &bMapping]()
		{
			WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
			Desc.size = Bytes;
			Desc.usage = WGPUBufferUsage_CopySrc;
			Desc.mappedAtCreation = true;
			WGPUBuffer Buffer = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
			bBuffer = Buffer != nullptr;
			if (Buffer)
			{
				bMapping = wgpuBufferGetMappedRange(Buffer, 0, 4) != nullptr;
				wgpuBufferUnmap(Buffer);
				wgpuBufferRelease(Buffer);
			}
		});
		const FString Line = FString::Printf(TEXT("WEBGPUHELLO dawn-mapped-create-probe size=%llu buffer=%d mapping=%d"), Bytes, bBuffer, bMapping);
		FPlatformMisc::LocalPrint(*Line);
		UE_LOGF(LogWebGPUHello, Display, "%ls", *Line);
	}
#endif

#if PLATFORM_WASM
	/**
	 * The words of a read-only lock of Buffer that differ from the 0xA5 pattern (Words when the lock returned nothing). With
	 * OutHeapFull, also whether a malloc of the lock's size fails while the lock still holds its memory
	 */
	uint32 T15CountWrongWords(FRHICommandListImmediate& RHICmdList, FRHIBuffer* Buffer, uint32 Words, bool* OutHeapFull = nullptr, uint32* OutLargestKiB = nullptr,
		uint32 Expected = 0xA5A5A5A5u)
	{
		const uint32* Data = static_cast<const uint32*>(RHICmdList.LockBuffer(Buffer, 0, Words * 4, RLM_ReadOnly));
		if (OutHeapFull)
		{
			void* SecondCopy = malloc(size_t(Words) * 4);
			*OutHeapFull = SecondCopy == nullptr;
			free(SecondCopy);
			for (uint32 KiB = Words * 4 / 1024; OutLargestKiB && KiB >= 16; KiB /= 2)
			{
				if (void* Probe = malloc(size_t(KiB) * 1024))
				{
					free(Probe);
					*OutLargestKiB = KiB;
					break;
				}
			}
		}
		uint32 Wrong = Data ? 0 : Words;
		for (uint32 Index = 0; Data && Index < Words; ++Index)
		{
			Wrong += Data[Index] != Expected ? 1 : 0;
		}
		RHICmdList.UnlockBuffer(Buffer);
		return Wrong;
	}

	/**
	 * -MapOOMTest (web only): a read-only buffer lock with the heap exhausted. The heap is filled with 16 KiB blocks from the
	 * toolchain's malloc (not FMemory, so the engine's out-of-memory handler is not involved) until malloc fails; one run of
	 * blocks is freed for the lock's memory and every eighth block for the lock's small allocations. The lock must still
	 * return the buffer's bytes (its copy needs no second heap block) and must not write anything over static data (checked
	 * against a snapshot of [0x400, 0x10000)). In the same state, a non-zero UAV clear of a 1 MiB buffer (run with the
	 * lock's hole taken) and a 256 KiB unlock written in the command buffer's order (WebGPUWriteBufferInOrder, with less
	 * than one copy of it free) must land their bytes, read back once the blocks are freed: their staging buffers are
	 * written without a wasm-heap copy of the mapping. heap_full and largest_free_kib report what a second 1 MiB block would have found while the lock held its
	 * memory (information only: the same setup on the allocating path is the red case)
	 */
	void T15MapOutOfMemory(FRHICommandListImmediate& RHICmdList)
	{
		constexpr uint32 Bytes = 1u << 20;
		constexpr uint32 Words = Bytes / 4;
		constexpr size_t BlockBytes = 16 * 1024;
		// the upload: a quarter of the hole, so the fillers that follow it take the rest
		constexpr uint32 WrittenWords = Words / 4;
		FBufferRHIRef Buffer;
		{
			// the pattern's memory is gone before the fill, so the fill sees the heap as the lock will
			TResourceArray<uint32> Pattern;
			Pattern.Init(0xA5A5A5A5u, Words);
			const FRHIBufferCreateDesc Desc = FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T15Mapped"), Words)
				.AddUsage(BUF_ShaderResource).SetInitialState(ERHIAccess::SRVCompute).SetInitActionResourceArray(&Pattern);
			Buffer = RHICmdList.CreateBuffer(Desc);
			RHICmdList.SubmitAndBlockUntilGPUIdle();
		}
		const uint32 ControlWrong = T15CountWrongWords(RHICmdList, Buffer, Words);   // positive control, before the fill
		const FRHIBufferCreateDesc ClearedDesc = FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T15Cleared"), Words)
			.AddUsage(BUF_ShaderResource | BUF_UnorderedAccess).SetInitialState(ERHIAccess::UAVCompute);
		FBufferRHIRef Cleared = RHICmdList.CreateBuffer(ClearedDesc);
		FUnorderedAccessViewRHIRef ClearedUAV = RHICmdList.CreateUnorderedAccessView(Cleared, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Cleared));
		const FRHIBufferCreateDesc WrittenDesc = FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T15Written"), WrittenWords)
			.AddUsage(BUF_ShaderResource).SetInitialState(ERHIAccess::SRVCompute);
		FBufferRHIRef Written = RHICmdList.CreateBuffer(WrittenDesc);
		const FRHIBufferCreateDesc OpenerDesc = FRHIBufferCreateDesc::CreateStructured<uint32>(TEXT("T15Opener"), 64)
			.AddUsage(BUF_ShaderResource | BUF_UnorderedAccess).SetInitialState(ERHIAccess::UAVCompute);
		FBufferRHIRef Opener = RHICmdList.CreateBuffer(OpenerDesc);
		FUnorderedAccessViewRHIRef OpenerUAV = RHICmdList.CreateUnorderedAccessView(Opener, FRHIViewDesc::CreateBufferUAV().SetTypeFromBuffer(Opener));
		RHICmdList.SubmitAndBlockUntilGPUIdle();

		// The blocks are chained through their own first word, so the fill is bounded by malloc alone
		void* Newest = nullptr;
		int32 NumBlocks = 0;
		while (void* Block = malloc(BlockBytes))
		{
			*static_cast<void**>(Block) = Newest;
			Newest = Block;
			++NumBlocks;
		}
		const int32 HoleStart = NumBlocks / 2, HoleBlocks = int32(Bytes / BlockBytes) + 8;
		void* Kept = nullptr;
		int32 Index = NumBlocks - 1;
		for (void* Block = Newest; Block; --Index)
		{
			void* Older = *static_cast<void**>(Block);
			if ((Index >= HoleStart && Index < HoleStart + HoleBlocks) || (Index % 8) == 0)
			{
				free(Block);
			}
			else
			{
				*static_cast<void**>(Block) = Kept;
				Kept = Block;
			}
			Block = Older;
		}
		constexpr uintptr_t Low = 0x400, Span = 0x10000 - 0x400;
		static uint8 Snapshot[Span];
		FMemory::Memcpy(Snapshot, reinterpret_cast<const void*>(Low), Span);

		bool bHeapFull = false;
		uint32 LargestKiB = 0;
		const uint32 Wrong = T15CountWrongWords(RHICmdList, Buffer, Words, &bHeapFull, &LargestKiB);

		// The writes. The hole is held until the clear has run (its pattern buffer then has no heap block to borrow); then the
		// unlock's own memory takes it, and a zero clear first opens the command buffer, so the unlock is written in its order
		void* Hold = FMemory::Malloc(Bytes);
		RHICmdList.ClearUAVUint(ClearedUAV, FUintVector4(0x11223344u, 0x11223344u, 0x11223344u, 0x11223344u));
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		FMemory::Free(Hold);
		// The write, recorded as the RHI runs a deferred lock at its unlock, but with one copy of the upload: inside a command
		// list lambda the lock goes straight to the RHI (its memory takes the hole) and the unlock hands that memory to the
		// executor's in-order write (the zero clear before it left the command buffer open). Between the two the rest of the
		// hole is taken in 64 KiB fillers, held until the GPU is idle, so less than one copy of the upload is free while the
		// executor writes it (the every-eighth 16 KiB blocks stay free for small allocations)
		void* Fillers = nullptr;
		FRHIBuffer* WrittenBuffer = Written.GetReference();
		RHICmdList.ClearUAVUint(OpenerUAV, FUintVector4(0, 0, 0, 0));
		RHICmdList.EnqueueLambda(TEXT("T15Write"), [WrittenBuffer, &Fillers](FRHICommandListBase& InRHICmdList)
		{
			uint32* Fill = static_cast<uint32*>(GDynamicRHI->RHILockBuffer(InRHICmdList, WrittenBuffer, 0, WrittenWords * 4, RLM_WriteOnly));
			for (uint32 Word = 0; Fill && Word < WrittenWords; ++Word)
			{
				Fill[Word] = 0x5A5A5A5Au;
			}
			while (void* Filler = malloc(64 * 1024))
			{
				*static_cast<void**>(Filler) = Fillers;
				Fillers = Filler;
			}
			GDynamicRHI->RHIUnlockBuffer(InRHICmdList, WrittenBuffer);
		});
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		int32 NumFillers = 0;
		while (Fillers)
		{
			void* Next = *static_cast<void**>(Fillers);
			free(Fillers);
			Fillers = Next;
			++NumFillers;
		}
		uint32 Changed = 0;
		const uint8* Now = reinterpret_cast<const uint8*>(Low);
		for (uintptr_t At = 0; At < Span; ++At)
		{
			Changed += Now[At] != Snapshot[At] ? 1 : 0;
		}
		while (Kept)
		{
			void* Next = *static_cast<void**>(Kept);
			free(Kept);
			Kept = Next;
		}
		// read back once the heap has room again (each read-only lock takes 1 MiB of its own)
		const uint32 ClearWrong = T15CountWrongWords(RHICmdList, Cleared, Words, nullptr, nullptr, 0x11223344u);
		const uint32 WriteWrong = T15CountWrongWords(RHICmdList, Written, WrittenWords, nullptr, nullptr, 0x5A5A5A5Au);
		Report(TEXT("T15-map-out-of-memory"), NumBlocks > 0 && ControlWrong == 0 && Wrong == 0 && ClearWrong == 0 && WriteWrong == 0 && Changed == 0,
			FString::Printf(TEXT("blocks=%d control_wrong_words=%u heap_full=%d largest_free_kib=%u wrong_words=%u clear_wrong_words=%u write_fillers=%d write_wrong_words=%u low_bytes_changed=%u"),
				NumBlocks, ControlWrong, bHeapFull, LargestKiB, Wrong, ClearWrong, NumFillers, WriteWrong, Changed));
	}

	/**
	 * -MapOOMTest (web only), the bindings leg: the RHI's remaining readers of the allocating mapped-range API (the query
	 * readbacks, the debug dumps) rely on the bindings returning NULL when their copy of the mapping cannot be allocated.
	 * With the heap filled with 16 KiB blocks until malloc fails and every fourth freed (room for small allocations, no
	 * two free blocks adjacent), the executor creates two 64 KiB buffers mapped at creation and asks for their mappings
	 * with wgpuBufferGetConstMappedRange and wgpuBufferGetMappedRange. Both must return NULL without writing from address 0:
	 * [0x400, 0x10000) is unchanged
	 */
	void T15BindingsOutOfMemory(FRHICommandListImmediate& RHICmdList)
	{
		constexpr uint32 Bytes = 64 * 1024;
		RHICmdList.SubmitAndBlockUntilGPUIdle();
		void* Kept = nullptr;
		int32 NumBlocks = 0, Index = 0;
		{
			void* Newest = nullptr;
			while (void* Block = malloc(16 * 1024))
			{
				*static_cast<void**>(Block) = Newest;
				Newest = Block;
				++NumBlocks;
			}
			for (void* Block = Newest; Block; ++Index)
			{
				void* Older = *static_cast<void**>(Block);
				if (Index % 4 == 0)
				{
					free(Block);
				}
				else
				{
					*static_cast<void**>(Block) = Kept;
					Kept = Block;
				}
				Block = Older;
			}
		}
		constexpr uintptr_t Low = 0x400, Span = 0x10000 - 0x400;
		static uint8 Snapshot[Span];
		FMemory::Memcpy(Snapshot, reinterpret_cast<const void*>(Low), Span);
		int32 Created = 0, ConstNull = 0, WritableNull = 0;
		GWebGPUExecutor.EnqueueAndWait([&Created, &ConstNull, &WritableNull]()
		{
			for (int32 Which = 0; Which < 2; ++Which)
			{
				WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
				Desc.size = Bytes;
				Desc.usage = WGPUBufferUsage_CopySrc;
				Desc.mappedAtCreation = true;
				WGPUBuffer Buffer = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
				if (!Buffer)
				{
					continue;
				}
				++Created;
				const void* Mapping = Which == 0 ? wgpuBufferGetConstMappedRange(Buffer, 0, Bytes) : wgpuBufferGetMappedRange(Buffer, 0, Bytes);
				(Which == 0 ? ConstNull : WritableNull) += Mapping == nullptr ? 1 : 0;
				wgpuBufferUnmap(Buffer);
				wgpuBufferDestroy(Buffer);   // destroyed, not only released: the browser frees its mapping memory now
				wgpuBufferRelease(Buffer);
			}
		});
		uint32 Changed = 0;
		const uint8* Now = reinterpret_cast<const uint8*>(Low);
		for (uintptr_t At = 0; At < Span; ++At)
		{
			Changed += Now[At] != Snapshot[At] ? 1 : 0;
		}
		while (Kept)
		{
			void* Next = *static_cast<void**>(Kept);
			free(Kept);
			Kept = Next;
		}
		Report(TEXT("T15-bindings-out-of-memory"), NumBlocks > 0 && Created == 2 && ConstNull == 1 && WritableNull == 1 && Changed == 0,
			FString::Printf(TEXT("blocks=%d created=%d const_null=%d writable_null=%d low_bytes_changed=%u"), NumBlocks, Created, ConstNull,
				WritableNull, Changed));
	}
#endif
}

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
#if PLATFORM_WASM
	// As LaunchWasm.cpp: static initialization ran on the browser main thread, which keeps the EStaticInit task tag and is the
	// static thread, so IsInGameThread() there (the WebGPU executor) said yes while its thread id said no: a handled ensure on
	// every run. The game thread is this pthread (-sPROXY_TO_PTHREAD)
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void*) { FTaskTagScope::SetTagNone(); }, nullptr);
	FWasmStartup::MountFileSystems("WebGPUHello");
#endif
	FTaskTagScope Scope(ETaskTag::EGameThread);
	if (int32 Ret = GEngineLoop.PreInit(ArgC, ArgV))
	{
		FPlatformMisc::LocalPrint(TEXT("WEBGPUHELLO FAIL preinit"));
		return Ret;
	}

	// Each test draws once with a new pipeline, and the RHI skips draws whose pipeline is still compiling
	// (r.WebGPU.AsyncPipelines): the tests create them synchronously
	FCommandLine::Append(TEXT(" -WebGPUSyncPipelines"));
	// The RHI without the engine (RHIInit's essentials)
	FGenericDataDrivenShaderPlatformInfo::Initialize();
	FPlatformMisc::LocalPrint(*FString::Printf(TEXT("WEBGPUHELLO engine dir %s, %d data-driven ini files, WEBGPU_ES3_1 = %d"), *FPaths::EngineDir(),
		FDataDrivenPlatformInfoRegistry::GetNumDataDrivenIniFiles(), int32(FDataDrivenShaderPlatformInfo::GetShaderPlatformFromName(FName(TEXT("SP_WEBGPU_ES3_1"))))));
	FWebGPUDynamicRHIModule& Module = FModuleManager::LoadModuleChecked<FWebGPUDynamicRHIModule>(TEXT("WebGPURHI"));
	if (!Module.IsSupported())
	{
		FPlatformMisc::LocalPrint(TEXT("WEBGPUHELLO FAIL rhi-not-supported"));
		return 2;
	}
	GDynamicRHI = Module.CreateRHI(ERHIFeatureLevel::ES3_1);
	GDynamicRHI->Init();
	FRHICommandListImmediate& RHICmdList = FRHICommandListImmediate::Get();
	RHICmdList.SetGPUMask(FRHIGPUMask::All());
	TArray<uint32> PixelFormatByteWidth;
	PixelFormatByteWidth.AddZeroed(PF_MAX);
	for (int32 Index = 0; Index < PF_MAX; ++Index) { PixelFormatByteWidth[Index] = GPixelFormats[Index].BlockBytes; }
	RHIPostInit(PixelFormatByteWidth);
	// Binds the immediate list's graphics context and creates the global resources (as the engine loop does after RHIInit)
	FRenderResource::InitPreRHIResources();
	FPlatformMisc::LocalPrint(*FString::Printf(TEXT("WEBGPUHELLO adapter %s"), *GRHIAdapterName));

	FString FailCreateBufferCase;
	if (FParse::Value(FCommandLine::Get(), TEXT("FailCreateBufferTest="), FailCreateBufferCase))
	{
		// T17 ends the run: it returns only when the RHI did not stop (a failure), and no fault it armed may reach another test
		T17FailCreateBuffer(RHICmdList, FailCreateBufferCase);
		FPlatformMisc::LocalPrint(*FString::Printf(TEXT("WEBGPUHELLO FAIL %s"), *GFirstFailure));
		GLog->Flush();
#if PLATFORM_WASM
		FWasmStartup::ExitProcess(1); // does not return
#else
		FPlatformMisc::RequestExitWithStatus(true, 1, TEXT("WebGPUHello T17 done"));
		return 1;
#endif
	}
#if !PLATFORM_WASM
	if (FParse::Param(FCommandLine::Get(), TEXT("DawnMappedCreateProbe")))
	{
		DawnMappedCreateProbe();
	}
#endif
	if (FParse::Param(FCommandLine::Get(), TEXT("DeferDestroyOffExecutorTest")))
	{
		// T20 ends the run: it returns only when no check stopped it (a failure), or as a skip where checks are compiled out
		T20DeferDestroyOffExecutor();
		const int32 Exit = GFailures == 0 ? 0 : 1;
		FPlatformMisc::LocalPrint(Exit == 0 ? TEXT("WEBGPUHELLO PASS") : *FString::Printf(TEXT("WEBGPUHELLO FAIL %s"), *GFirstFailure));
		GLog->Flush();
#if PLATFORM_WASM
		FWasmStartup::ExitProcess(Exit); // does not return
#else
		FPlatformMisc::RequestExitWithStatus(true, Exit, TEXT("WebGPUHello T20 done"));
		return Exit;
#endif
	}
	FString PipelineInternalErrorCase;
	if (FParse::Value(FCommandLine::Get(), TEXT("PipelineInternalErrorTest="), PipelineInternalErrorCase))
	{
		// T25 ends the run: the fault it injects stays in the pipeline cache
		CreateShaders();
		GCurrentTest = TEXT("T25PipelineInternalError");
		T25PipelineInternalError(RHICmdList, PipelineInternalErrorCase);
		const int32 Exit = GFailures == 0 ? 0 : 1;
		FPlatformMisc::LocalPrint(Exit == 0 ? TEXT("WEBGPUHELLO PASS") : *FString::Printf(TEXT("WEBGPUHELLO FAIL %s"), *GFirstFailure));
		GLog->Flush();
#if PLATFORM_WASM
		FWasmStartup::ExitProcess(Exit); // does not return
#else
		FPlatformMisc::RequestExitWithStatus(true, Exit, TEXT("WebGPUHello T25 done"));
		return Exit;
#endif
	}
	FRunWatchdog Watchdog;
	Watchdog.Start();
	CreateShaders();
	GCurrentTest = TEXT("T1Clear");
	T1Clear(RHICmdList);
	GCurrentTest = TEXT("T2Triangle");
	T2Triangle(RHICmdList);
	GCurrentTest = TEXT("T3Winding");
	T3Winding(RHICmdList);
	GCurrentTest = TEXT("T4Depth");
	T4Depth(RHICmdList);
	GCurrentTest = TEXT("T5Texture");
	T5Texture(RHICmdList);
	GCurrentTest = TEXT("T6Uniforms");
	T6Uniforms(RHICmdList);
	GCurrentTest = TEXT("T7Compute");
	T7Compute(RHICmdList);
	GCurrentTest = TEXT("T8Copies");
	T8Copies(RHICmdList);
	GCurrentTest = TEXT("T9Msaa");
	T9Msaa(RHICmdList);
	GCurrentTest = TEXT("T10Draws");
	T10Draws(RHICmdList);
	GCurrentTest = TEXT("T11BC1");
	T11BC1(RHICmdList);
	GCurrentTest = TEXT("T29BCReadback");
	T29BCReadback(RHICmdList);
	GCurrentTest = TEXT("T12DepthSample");
	T12DepthSample(RHICmdList);
	GCurrentTest = TEXT("T13GPUScene");
	T13GPUScene(RHICmdList);
	GCurrentTest = TEXT("T14GBuffer");
	T14GBuffer(RHICmdList);
	GCurrentTest = TEXT("T16Readbacks");
	T16Readbacks(RHICmdList);
	GCurrentTest = TEXT("T18Readbacks");
	T18Readbacks(RHICmdList);
	T23WireframeLine(RHICmdList);
	GCurrentTest = TEXT("T21ReadbackPlacement");
	T21ReadbackPlacement(RHICmdList);
	GCurrentTest = TEXT("T19TwinCoherence");
	T19TwinCoherence(RHICmdList);
	GCurrentTest = TEXT("T27UploadInPass");
	T27UploadInPass(RHICmdList);
	GCurrentTest = TEXT("T24SubwordLock");
	T24SubwordLock(RHICmdList);
	T28NarrowedBarrierReport(RHICmdList);
	if (FParse::Param(FCommandLine::Get(), TEXT("present")))
	{
		GCurrentTest = TEXT("PresentTriangle");
		PresentTriangle(RHICmdList);
	}
	int32 GPUFrameTimeFrames = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("GPUFrameTimeTest="), GPUFrameTimeFrames) || FParse::Param(FCommandLine::Get(), TEXT("GPUFrameTimeTest")))
	{
		GCurrentTest = TEXT("T26GPUFrameTime");
		T26GPUFrameTime(RHICmdList, GPUFrameTimeFrames > 0 ? GPUFrameTimeFrames : 240);
	}
	int32 FrameLoopFrames = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("frameloop="), FrameLoopFrames) || FParse::Param(FCommandLine::Get(), TEXT("frameloop")))
	{
		GCurrentTest = TEXT("frameloop");
		FrameLoop(RHICmdList, FrameLoopFrames > 0 ? FrameLoopFrames : 600);
	}
#if PLATFORM_WASM
	if (FParse::Param(FCommandLine::Get(), TEXT("MapOOMTest")))
	{
		GCurrentTest = TEXT("T15MapOutOfMemory");
		T15MapOutOfMemory(RHICmdList);
		GCurrentTest = TEXT("T15BindingsOutOfMemory");
		T15BindingsOutOfMemory(RHICmdList);
	}
#endif
	GCurrentTest = TEXT("final-submit");
	RHICmdList.SubmitAndBlockUntilGPUIdle();
	Watchdog.Stop();

	const int32 Errors = GWebGPUErrorCount.load();
	Report(TEXT("webgpu-errors"), Errors == 0, FString::Printf(TEXT("%d"), Errors));
	const FString Result = GFailures == 0 ? FString(TEXT("WEBGPUHELLO PASS")) : FString::Printf(TEXT("WEBGPUHELLO FAIL %s"), *GFirstFailure);
	FPlatformMisc::LocalPrint(*Result);
	GLog->Flush();
#if PLATFORM_WASM
	FWasmStartup::ExitProcess(GFailures == 0 ? 0 : 1);
#else
	FPlatformMisc::RequestExitWithStatus(true, GFailures == 0 ? 0 : 1, TEXT("WebGPUHello done"));
	return GFailures == 0 ? 0 : 1;
#endif
}

#if PLATFORM_WINDOWS
// The frame loop's window, last in the file so the Windows headers' macros reach nothing above
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
	/** A borderless window placed off-screen (no focus, no taskbar button), for a viewport to present into */
	void* CreateFrameLoopWindow(uint32 Width, uint32 Height)
	{
		HWND Window = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"WebGPUHello frame loop", WS_POPUP,
			-10000, -10000, int(Width), int(Height), nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr);
		if (Window)
		{
			::ShowWindow(Window, SW_SHOWNOACTIVATE);
		}
		return Window;
	}

	/** The window's messages, once a frame, so it does not read as hung */
	void PumpFrameLoopWindow()
	{
		MSG Message;
		while (::PeekMessageW(&Message, nullptr, 0, 0, PM_REMOVE))
		{
			::TranslateMessage(&Message);
			::DispatchMessageW(&Message);
		}
	}
}
#endif
