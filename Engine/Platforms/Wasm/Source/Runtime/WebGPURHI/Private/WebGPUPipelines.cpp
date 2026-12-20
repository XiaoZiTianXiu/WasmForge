// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The pipeline cache, split out of WebGPUCommands.cpp, with the cache moved out of the
// executor state into this file.

#include "WebGPUPipelines.h"
#include "WebGPUPipelinePrewarm.h"
#include "WebGPUStats.h"
#include "WebGPURenderBundles.h"
#include "Misc/Crc.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeLock.h"
#include "Misc/ScopeExit.h"
#include <atomic>

#if PLATFORM_WASM
#include <emscripten/em_js.h>

// The page's failed-pipeline hook (Build/Template/wasm-play.js, globalThis.ueOnWebGPUPipelineFailed(kind, entry, message, desktop,
// limit)), once per pipeline whose creation failed validation or that was not created because it exceeds the device's limits, so
// the page can start the forward tier or say why the game stops. desktop is true on every tier above forward (desktop or mobile
// deferred): the page can fall back from it. limit is true when the pipeline was not created because the shader exceeds the
// device's workgroup limits. tier is the renderer the RHI runs (forward, deferred or desktop), so the page need not guess it
// Nothing happens on a page without it. EM_JS passes a pointer as a BigInt on wasm64, so it is made a Number for UTF8ToString
EM_JS(void, WebGPUCallPagePipelineFailed, (int bCompute, const char* Entry, const char* Message, int bDesktop, int bDeviceLimit, int Tier), {
	if (typeof globalThis["ueOnWebGPUPipelineFailed"] !== "function") {
		return;
	}
	try {
		globalThis["ueOnWebGPUPipelineFailed"](bCompute ? "compute" : "render", Entry ? UTF8ToString(Number(Entry)) : "", Message ? UTF8ToString(Number(Message)) : "", !!bDesktop, !!bDeviceLimit, ["forward", "deferred", "desktop"][Tier] || "");
	} catch (Error) {
		console.error(Error);
	}
});

#if !UE_BUILD_SHIPPING
// Test only (r.WebGPU.Test.PipelineInternalError): the page's next createRenderPipeline or createComputePipeline returns an
// invalid pipeline and reports a GPUInternalError, as a browser does when the pipeline's compile fails inside its GPU process.
// The first call wraps the device's pushErrorScope and popErrorScope (a shadow stack per device) and its create calls. The
// invalid object is a real one (the descriptor names an entry point its module lacks; that validation error is consumed here),
// and the internal error goes where the browser would send it: to the innermost open "internal" error scope, else to the
// device's uncapturederror event. Prints "FAULT <call> injected internal error (...)"
EM_JS(void, WebGPUTestArmPipelineInternalError, (), {
	const Proto = GPUDevice.prototype;
	if (!Proto.__ueInternalErrorTest) {
		const State = { armed: false, stacks: new WeakMap() };
		Proto.__ueInternalErrorTest = State;
		const Push = Proto.pushErrorScope, Pop = Proto.popErrorScope;
		const StackOf = (Device) => { let Stack = State.stacks.get(Device); if (!Stack) { Stack = []; State.stacks.set(Device, Stack); } return Stack; };
		Proto.pushErrorScope = function (Filter) { StackOf(this).push({ filter: Filter, error: null }); return Push.call(this, Filter); };
		Proto.popErrorScope = function () {
			const Shadow = StackOf(this).pop();
			const Answer = Pop.call(this);
			return Shadow && Shadow.error ? Answer.then((Error) => Error || Shadow.error) : Answer;
		};
		const Wrap = (Name, Stage) => {
			const Create = Proto[Name];
			Proto[Name] = function (Desc) {
				if (!State.armed) {
					return Create.call(this, Desc);
				}
				State.armed = false;
				const Bad = Object.assign({}, Desc);
				Bad[Stage] = Object.assign({}, Desc[Stage], { entryPoint: "UeTestPipelineInternalErrorMissingEntryPoint" });
				Push.call(this, "validation");
				const Invalid = Create.call(this, Bad);
				Pop.call(this).then(() => {});
				const Injected = new GPUInternalError("injected (r.WebGPU.Test.PipelineInternalError): " + Name + " failed inside the GPU process");
				const Stack = StackOf(this);
				let Target = null;
				for (let Index = Stack.length - 1; Index >= 0 && !Target; --Index) {
					if (Stack[Index].filter === "internal") { Target = Stack[Index]; }
				}
				if (Target) {
					Target.error = Target.error || Injected;
				} else {
					const Device = this;
					setTimeout(() => Device.dispatchEvent(new GPUUncapturedErrorEvent("uncapturederror", { error: Injected })), 0);
				}
				console.log("FAULT " + Name + " injected internal error (" + (Target ? "to the innermost internal error scope" : "uncaptured: no internal error scope open") + ")");
				return Invalid;
			};
		};
		Wrap("createRenderPipeline", "vertex");
		Wrap("createComputePipeline", "compute");
	}
	Proto.__ueInternalErrorTest.armed = true;
});
#endif
#endif

using namespace UE::WebGPU;

/** Render pipelines a draw is waiting for (skipped while they compile), and all such skipped draws (the loading cover
 *  waits for the first; the game reports the second after the lift: no pop-in) */
extern std::atomic<int32> GWantedRenderPipelines;
extern std::atomic<int32> GDrawsSkippedPending;

namespace
{
	/** The `@location(N)` attributes of a parameter or member list and each one's `@interpolate(...)` (empty: perspective) */
	void CollectInterpolation(const FString& Text, TMap<int32, FString>& Out)
	{
		for (int32 At = Text.Find(TEXT("@location(")); At != INDEX_NONE; At = Text.Find(TEXT("@location("), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 10))
		{
			const int32 Location = FCString::Atoi(*Text + At + 10);
			const int32 Colon = Text.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
			const FString Attributes = Text.Mid(At, Colon == INDEX_NONE ? 64 : Colon - At);
			const int32 Interp = Attributes.Find(TEXT("@interpolate("));
			Out.Add(Location, Interp == INDEX_NONE ? FString() : Attributes.Mid(Interp, Attributes.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Interp) - Interp + 1));
		}
	}

	/** The body of `struct Name { ... }` in WGSL text, empty when there is none */
	FString StructBody(const FString& Wgsl, const FString& Name, int32* OutStart = nullptr, int32* OutEnd = nullptr)
	{
		const int32 At = Wgsl.Find(FString::Printf(TEXT("struct %s {"), *Name), ESearchCase::CaseSensitive);
		if (At == INDEX_NONE)
		{
			return FString();
		}
		const int32 Open = Wgsl.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
		const int32 Close = Wgsl.Find(TEXT("\n}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
		if (OutStart) { *OutStart = Open + 1; }
		if (OutEnd) { *OutEnd = Close; }
		return Close == INDEX_NONE ? FString() : Wgsl.Mid(Open + 1, Close - Open - 1);
	}

	/** The parameter list of `fn Entry(...)` and the text after it up to the body's `{` */
	bool EntrySignature(const FString& Wgsl, const FAnsiString& Entry, FString& OutParams, FString& OutReturn)
	{
		const int32 At = Wgsl.Find(FString::Printf(TEXT("fn %hs("), *Entry), ESearchCase::CaseSensitive);
		if (At == INDEX_NONE)
		{
			return false;
		}
		const int32 Open = Wgsl.Find(TEXT("("), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
		int32 Depth = 0, Close = INDEX_NONE;
		for (int32 Index = Open; Index < Wgsl.Len(); ++Index)
		{
			Depth += Wgsl[Index] == TEXT('(') ? 1 : (Wgsl[Index] == TEXT(')') ? -1 : 0);
			if (Depth == 0) { Close = Index; break; }
		}
		const int32 Body = Close == INDEX_NONE ? INDEX_NONE : Wgsl.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Close);
		if (Body == INDEX_NONE)
		{
			return false;
		}
		OutParams = Wgsl.Mid(Open + 1, Close - Open - 1);
		OutReturn = Wgsl.Mid(Close + 1, Body - Close - 1);
		return true;
	}

	/**
	 * D3D lets the pixel shader's inputs decide each varying's interpolation (UE's vertex
	 * shaders often write `noperspective` outputs that the pixel shader reads without it), while WebGPU rejects a pipeline
	 * whose vertex output and fragment input differ ("interpolation type (Linear) ... different from ... (Perspective)"; the
	 * deferred lights' pipelines failed). The vertex module, with each output's @interpolate made the pixel shader's for that
	 * location; cached per pixel shader interpolation set.
	 */
	/** WasmForge Wave 7: Counter of vertex shaders patched with unorm8x4 BGRA->RGBA (.zyxw) swizzle when !bSupportsBgraVertexFormat. */
	std::atomic<int32> GBgraSwizzleShadersPatched{0};

	/** Splits top-level comma-separated WGSL parameter declarations, respecting (...) and <...>. */
	void SplitWgslTopLevelParams(const FString& Params, TArray<FString>& OutParams)
	{
		OutParams.Reset();
		int32 ParenDepth = 0;
		int32 AngleDepth = 0;
		int32 Start = 0;
		for (int32 I = 0; I < Params.Len(); ++I)
		{
			const TCHAR Ch = Params[I];
			if (Ch == TEXT('(')) { ++ParenDepth; }
			else if (Ch == TEXT(')') && ParenDepth > 0) { --ParenDepth; }
			else if (Ch == TEXT('<')) { ++AngleDepth; }
			else if (Ch == TEXT('>') && AngleDepth > 0) { --AngleDepth; }
			else if (Ch == TEXT(',') && ParenDepth == 0 && AngleDepth == 0)
			{
				const FString Part = Params.Mid(Start, I - Start).TrimStartAndEnd();
				if (!Part.IsEmpty()) { OutParams.Add(Part); }
				Start = I + 1;
			}
		}
		const FString Last = Params.Mid(Start).TrimStartAndEnd();
		if (!Last.IsEmpty()) { OutParams.Add(Last); }
	}

	/** WasmForge Wave 7: Injects .zyxw (BGRA->RGBA) swizzle for VET_Color vertex inputs when using unorm8x4 fallback. */
	bool ApplyBgraColorSwizzleWgsl(FString& VertexWgsl, const FAnsiString& EntryPoint, uint32 BgraColorMask)
	{
		if (BgraColorMask == 0)
		{
			return false;
		}
		const FString FnMarker = FString::Printf(TEXT("fn %hs("), *EntryPoint);
		const int32 FnAt = VertexWgsl.Find(FnMarker, ESearchCase::CaseSensitive);
		if (FnAt == INDEX_NONE)
		{
			return false;
		}
		const int32 OpenParen = VertexWgsl.Find(TEXT("("), ESearchCase::CaseSensitive, ESearchDir::FromStart, FnAt);
		int32 Depth = 0;
		int32 CloseParen = INDEX_NONE;
		for (int32 I = OpenParen; I < VertexWgsl.Len(); ++I)
		{
			Depth += VertexWgsl[I] == TEXT('(') ? 1 : (VertexWgsl[I] == TEXT(')') ? -1 : 0);
			if (Depth == 0) { CloseParen = I; break; }
		}
		const int32 OpenBrace = CloseParen == INDEX_NONE ? INDEX_NONE : VertexWgsl.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, CloseParen);
		if (OpenBrace == INDEX_NONE)
		{
			return false;
		}
		const FString OrigParams = VertexWgsl.Mid(OpenParen + 1, CloseParen - OpenParen - 1);
		TArray<FString> Parts;
		SplitWgslTopLevelParams(OrigParams, Parts);
		TArray<FString> NewParts;
		TArray<FString> InjectLines;
		bool bAnyPatched = false;

		for (const FString& Part : Parts)
		{
			const int32 Colon = Part.Find(TEXT(":"));
			if (Colon == INDEX_NONE)
			{
				NewParts.Add(Part);
				continue;
			}
			const FString Lhs = Part.Left(Colon).TrimStartAndEnd();
			const FString Rhs = Part.Mid(Colon + 1).TrimStartAndEnd();
			// Extract identifier name (last identifier token before ':')
			int32 IdEnd = Lhs.Len();
			int32 IdStart = IdEnd;
			while (IdStart > 0 && (FChar::IsAlnum(Lhs[IdStart - 1]) || Lhs[IdStart - 1] == TEXT('_'))) { --IdStart; }
			const FString ParamName = Lhs.Mid(IdStart, IdEnd - IdStart);
			if (ParamName.IsEmpty())
			{
				NewParts.Add(Part);
				continue;
			}

			// Case A: Direct @location(N) parameter on entry point
			const int32 LocAt = Lhs.Find(TEXT("@location("));
			if (LocAt != INDEX_NONE)
			{
				const int32 Loc = FCString::Atoi(*Lhs + LocAt + 10);
				if (Loc >= 0 && Loc < 32 && (BgraColorMask & (1u << uint32(Loc))) != 0 && Rhs.Contains(TEXT("vec4")))
				{
					const FString RawParam = FString::Printf(TEXT("_wf_in_%s"), *ParamName);
					NewParts.Add(Lhs.Left(IdStart) + RawParam + TEXT(" : ") + Rhs);
					InjectLines.Add(FString::Printf(TEXT("  let %s = %s.zyxw;"), *ParamName, *RawParam));
					bAnyPatched = true;
					continue;
				}
				NewParts.Add(Part);
				continue;
			}

			// Case B: Struct parameter containing @location(N) fields
			int32 TypeEnd = 0;
			while (TypeEnd < Rhs.Len() && (FChar::IsAlnum(Rhs[TypeEnd]) || Rhs[TypeEnd] == TEXT('_'))) { ++TypeEnd; }
			const FString StructType = Rhs.Left(TypeEnd);
			const FString Body = !StructType.IsEmpty() ? StructBody(VertexWgsl, StructType) : FString();
			if (!Body.IsEmpty())
			{
				TArray<FString> MemberLines;
				Body.ParseIntoArrayLines(MemberLines, true);
				TArray<FString> SwizzleFields;
				for (const FString& MLine : MemberLines)
				{
					const int32 MLocAt = MLine.Find(TEXT("@location("));
					const int32 MColon = MLine.Find(TEXT(":"));
					if (MLocAt == INDEX_NONE || MColon == INDEX_NONE || MColon < MLocAt)
					{
						continue;
					}
					const int32 MLoc = FCString::Atoi(*MLine + MLocAt + 10);
					if (MLoc < 0 || MLoc >= 32 || (BgraColorMask & (1u << uint32(MLoc))) == 0)
					{
						continue;
					}
					const FString MType = MLine.Mid(MColon + 1).TrimStartAndEnd();
					if (!MType.Contains(TEXT("vec4")))
					{
						continue;
					}
					const FString MLhs = MLine.Left(MColon).TrimStartAndEnd();
					int32 FStart = MLhs.Len();
					while (FStart > 0 && (FChar::IsAlnum(MLhs[FStart - 1]) || MLhs[FStart - 1] == TEXT('_'))) { --FStart; }
					const FString FieldName = MLhs.Mid(FStart);
					if (!FieldName.IsEmpty())
					{
						SwizzleFields.Add(FieldName);
					}
				}
				if (SwizzleFields.Num() > 0)
				{
					const FString RawParam = FString::Printf(TEXT("_wf_in_%s"), *ParamName);
					NewParts.Add(Lhs.Left(IdStart) + RawParam + TEXT(" : ") + Rhs);
					InjectLines.Add(FString::Printf(TEXT("  var %s = %s;"), *ParamName, *RawParam));
					for (const FString& FieldName : SwizzleFields)
					{
						InjectLines.Add(FString::Printf(TEXT("  %s.%s = %s.%s.zyxw;"), *ParamName, *FieldName, *ParamName, *FieldName));
					}
					bAnyPatched = true;
					continue;
				}
			}
			NewParts.Add(Part);
		}

		if (!bAnyPatched)
		{
			return false;
		}
		const FString JoinedParams = FString::Join(NewParts, TEXT(", "));
		const FString Injected = TEXT("\n") + FString::Join(InjectLines, TEXT("\n")) + TEXT("\n");
		VertexWgsl = VertexWgsl.Left(OpenParen + 1) + JoinedParams + VertexWgsl.Mid(CloseParen, (OpenBrace + 1) - CloseParen) + Injected + VertexWgsl.Mid(OpenBrace + 1);
		return true;
	}

	WGPUShaderModule VertexModuleMatching(FWebGPUShaderData* VS, FWebGPUShaderData* PS, uint32 BgraColorMask = 0)
	{
		WGPUShaderModule Base = VS->ModuleNow();
		if (!Base)
		{
			return Base;
		}
		const bool bNeedBgraSwizzle = (BgraColorMask != 0);
		if (!PS && !bNeedBgraSwizzle)
		{
			return Base;
		}
		TArray<ANSICHAR> Scratch;
		TMap<int32, FString> Wanted;
		if (PS)
		{
			const FString Fragment(PS->Wgsl(Scratch, TEXT("pixel interface")));
			FString Params, Return;
			if (EntrySignature(Fragment, PS->EntryPoint, Params, Return))
			{
				CollectInterpolation(Params, Wanted);
				// Inputs in a struct parameter (`v : SomeIn`): its members
				for (int32 At = Params.Find(TEXT(":")); At != INDEX_NONE; At = Params.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
				{
					FString Type = Params.Mid(At + 1).TrimStart();
					int32 End = 0;
					while (End < Type.Len() && (FChar::IsAlnum(Type[End]) || Type[End] == TEXT('_'))) { ++End; }
					Type.LeftInline(End);
					if (!Type.IsEmpty())
					{
						CollectInterpolation(StructBody(Fragment, Type), Wanted);
					}
				}
			}
		}
		if (Wanted.Num() == 0 && !bNeedBgraSwizzle)
		{
			return Base;
		}
		FString Vertex(VS->Wgsl(Scratch, bNeedBgraSwizzle ? TEXT("vertex bgra swizzle") : TEXT("vertex interface")));
		FString VSParams, VSReturn;
		int32 Start = INDEX_NONE, End = INDEX_NONE;
		FString Body;
		TMap<int32, FString> Have;
		uint32 Key = 0x1A7E5;
		bool bDiffers = false;
		if (Wanted.Num() > 0 && EntrySignature(Vertex, VS->EntryPoint, VSParams, VSReturn))
		{
			FString OutType = VSReturn.Replace(TEXT("->"), TEXT("")).TrimStartAndEnd();
			Body = StructBody(Vertex, OutType, &Start, &End);
			if (!Body.IsEmpty())
			{
				CollectInterpolation(Body, Have);
				for (const TPair<int32, FString>& Pair : Wanted)
				{
					const FString* Current = Have.Find(Pair.Key);
					bDiffers |= Current && *Current != Pair.Value;
					Key = HashCombine(Key, HashCombine(uint32(Pair.Key), GetTypeHash(Pair.Value)));
				}
			}
		}
		if (bNeedBgraSwizzle)
		{
			Key = HashCombine(Key, HashCombine(0xB64A0001u, BgraColorMask));
		}
		if (!bDiffers && !bNeedBgraSwizzle)
		{
			return Base;
		}
		if (WGPUShaderModule* Found = VS->Variants.Find(Key))
		{
			return *Found;
		}
		FString Patched = Vertex;
		if (bDiffers && !Body.IsEmpty())
		{
			TArray<FString> Lines;
			Body.ParseIntoArrayLines(Lines, false);
			for (FString& Line : Lines)
			{
				const int32 At = Line.Find(TEXT("@location("));
				if (At == INDEX_NONE)
				{
					continue;
				}
				const FString* Target = Wanted.Find(FCString::Atoi(*Line + At + 10));
				if (!Target)
				{
					continue;
				}
				const int32 Interp = Line.Find(TEXT("@interpolate("));
				if (Interp != INDEX_NONE)
				{
					const int32 Close = Line.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Interp);
					Line = Line.Left(Interp) + Line.Mid(Close + 1);
				}
				const int32 AfterLocation = Line.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At) + 1;
				Line = Line.Left(AfterLocation) + (Target->IsEmpty() ? FString() : TEXT(" ") + *Target) + Line.Mid(AfterLocation);
			}
			Patched = Vertex.Left(Start) + TEXT("\n") + FString::Join(Lines, TEXT("\n")) + Vertex.Mid(End);
		}
		bool bSwizzled = false;
		if (bNeedBgraSwizzle)
		{
			bSwizzled = ApplyBgraColorSwizzleWgsl(Patched, VS->EntryPoint, BgraColorMask);
			if (bSwizzled)
			{
				const int32 Count = GBgraSwizzleShadersPatched.fetch_add(1) + 1;
				if (Count <= 16 || (Count % 32) == 0)
				{
					UE_LOGF(LogWebGPU, Display, "WebGPU: patched vertex shader %hs with unorm8x4 BGRA->RGBA (.zyxw) swizzle (mask=0x%x, total=%d)", *VS->EntryPoint, BgraColorMask, Count);
				}
			}
		}
		if (!bDiffers && !bSwizzled)
		{
			VS->Variants.Add(Key, Base);
			return Base;
		}
		const FTCHARToUTF8 Utf8(*Patched);
		WGPUShaderModule Module = VS->CreateModule(FAnsiStringView(Utf8.Get(), Utf8.Length()), bSwizzled ? TEXT("bgra-swizzle variant") : TEXT("interpolation variant"));
		VS->Variants.Add(Key, Module);
		return Module;
	}

	/** Render pipelines compile with createRenderPipelineAsync, and a draw whose
	 *  pipeline is still compiling is skipped (no bind groups, no wait), so a first use costs no frame time. The browser
	 *  compiles a sync pipeline at the next submit, which made the loading cover's 1.7-5 s frames. */
	TAutoConsoleVariable<int32> CVarAsyncPipelines(
		TEXT("r.WebGPU.AsyncPipelines"), 1,
		TEXT("1: create render pipelines asynchronously and skip their draws until they are ready (0: create at the first draw;")
		TEXT(" -WebGPUSyncPipelines sets 0, the route for Shipping, which ignores cvar overrides). Default 1: the measured A/B")
		TEXT(" cut the cold load's worst frame from 4.7-5.3 s to 1.2-1.3 s"),
		ECVF_Default);

	/** WasmForge: Zero-black-frame policy. Unlike disabling r.WebGPU.AsyncPipelines globally, this keeps loading-cover
	 *  prewarm asynchronous (fast cold start) while guaranteeing live frame draws never skip for an in-flight compile,
	 *  eliminating transient black silhouettes / black mosaic blocks on first view. */
	TAutoConsoleVariable<int32> CVarZeroBlackFrame(
		TEXT("r.WebGPU.ZeroBlackFrame"), 0,
		TEXT("1: keep prewarm async during the loading cover, but never skip live draws while a render pipeline compiles (eliminates transient black blocks). Automatically active under -WebGPUZeroBlackFrame or -WebGPUDomesticSafeMode."),
		ECVF_Default);

	/** Compute pipelines a prewarm is still compiling (read only; the loading cover counts them). A dispatch that
	 *  comes first makes its pipeline synchronously */
	int32 GPendingComputePipelines = 0;
	/** The count itself: raised when a prewarm is queued (the game thread), so a bake that checks right after the queueing
	 *  sees it before the executor ran the request (the bake was queued 0.19 s after the prewarm, before the
	 *  executor counted it); the cvar mirrors it */
	std::atomic<int32> GComputeInFlight{0};
	void ComputeInFlight(int32 Delta) { GPendingComputePipelines = GComputeInFlight.fetch_add(Delta) + Delta; }
	FAutoConsoleVariableRef CVarPendingComputePipelines(
		TEXT("r.WebGPU.PendingComputePipelines"), GPendingComputePipelines,
		TEXT("Compute pipelines being compiled asynchronously by a prewarm (WebGPUPrewarmComputePipeline)"),
		ECVF_ReadOnly);

	/** Render pipelines still compiling; the loading cover waits for 0 (r.WebGPU.PendingPipelines, read only) */
	int32 GPendingPipelines = 0;
	FAutoConsoleVariableRef CVarPendingPipelines(
		TEXT("r.WebGPU.PendingPipelines"), GPendingPipelines,
		TEXT("Render pipelines being compiled asynchronously (r.WebGPU.AsyncPipelines)"),
		ECVF_ReadOnly);

	/** Render pipeline creation statistics, logged each time the async queue drains ("WebGPU pipelines: ...") */
	struct FPipelineStats
	{
		int32 Created = 0;          // render pipelines created, sync and async
		int32 BatchDone = 0;        // async completions since the last log
		double BatchFirstS = -1.0;  // the batch's first request
		double BatchSumMs = 0.0, BatchMaxMs = 0.0;
		TMap<uint32, double> StartS; // pending key -> request time
		// -WebGPUPipelineLog: what makes pipelines distinct (shader pairs, layout signatures, pass formats, states)
		TSet<uint64> ShaderPairs, SignaturePairs, PassFormats, States;
	};
	FPipelineStats& PipelineStats()
	{
		static FPipelineStats Stats;
		return Stats;
	}

	/** A draw whose render pipeline writes depth or stencil is never skipped while that pipeline compiles asynchronously.
	 *  The renderer cannot see the skip (this RHI has no PSO precache), and later passes build on the depth buffer: on a camera
	 *  cut, moving primitives write depth in the depth prepass instead of the velocity pass (a prepass variant used only on
	 *  cut frames), and with that draw skipped the depth-equal base pass drops the mesh for the frame; shadow depths and
	 *  occlusion read the same hole. Such a pipeline is created synchronously at its draw (as on D3D12), replacing an
	 *  asynchronous one still compiling. Draws that write neither (the depth-equal base pass, translucency, post) still skip */
	TAutoConsoleVariable<int32> CVarSyncDepthWrites(
		TEXT("r.WebGPU.SyncDepthWrites"), 1,
		TEXT("1: a render pipeline that writes depth or stencil is created synchronously at the draw that needs it, so that draw")
		TEXT(" is never skipped (each such compile is logged); 0: it follows r.WebGPU.AsyncPipelines like every other pipeline"),
		ECVF_Default);

	/** Draws skipped because their depth- or stencil-writing pipeline was still compiling (r.WebGPU.SyncDepthWrites 0), and
	 *  depth- or stencil-writing pipelines created synchronously at their draw */
	int32 GSkippedDepthDraws = 0;
	FAutoConsoleVariableRef CVarSkippedDepthDraws(
		TEXT("r.WebGPU.SkippedDepthDraws"), GSkippedDepthDraws,
		TEXT("Draws that write depth or stencil skipped while their pipeline compiled (r.WebGPU.SyncDepthWrites 0)"),
		ECVF_ReadOnly);
	int32 GSyncDepthPipelines = 0;
	FAutoConsoleVariableRef CVarSyncDepthPipelines(
		TEXT("r.WebGPU.SyncDepthPipelines"), GSyncDepthPipelines,
		TEXT("Render pipelines that write depth or stencil, created synchronously at their draw (r.WebGPU.SyncDepthWrites)"),
		ECVF_ReadOnly);

	/** Whether a pipeline for this state writes depth or stencil in the current pass (as its WGPUDepthStencilState is made) */
	bool WritesDepthOrStencil(const FGraphicsPipelineStateInitializer& Init, WGPUTextureFormat DepthFormat)
	{
		if (DepthFormat == WGPUTextureFormat_Undefined || !Init.DepthStencilState)
		{
			return false;
		}
		const FDepthStencilStateInitializerRHI& D = static_cast<FWebGPUDepthStencilState*>(Init.DepthStencilState)->Initializer;
		if (D.bEnableDepthWrite)
		{
			return true;
		}
		const bool bStencilFormat = DepthFormat == WGPUTextureFormat_Depth24PlusStencil8 || DepthFormat == WGPUTextureFormat_Depth32FloatStencil8;
		if (!bStencilFormat || D.StencilWriteMask == 0 || !(D.bEnableFrontFaceStencil || D.bEnableBackFaceStencil))
		{
			return false;
		}
		auto Writes = [](EStencilOp Fail, EStencilOp DepthFail, EStencilOp Pass) { return Fail != SO_Keep || DepthFail != SO_Keep || Pass != SO_Keep; };
		const bool bFront = Writes(D.FrontFaceStencilFailStencilOp, D.FrontFaceDepthFailStencilOp, D.FrontFacePassStencilOp);
		const bool bBack = D.bEnableBackFaceStencil ? Writes(D.BackFaceStencilFailStencilOp, D.BackFaceDepthFailStencilOp, D.BackFacePassStencilOp) : bFront;
		return bFront || bBack;
	}

	/** The render and compute pipelines, by key */
	TMap<uint32, FCachedPipeline>& Pipelines()
	{
		static TMap<uint32, FCachedPipeline> Cache;
		return Cache;
	}

	/** A shader's content hash for the key, so a prewarmed pipeline and the draw
	 *  that later needs it meet (two RHI shaders with one hash are the same WGSL) */
	uint32 ShaderKeyOf(FRHIShader* Shader)
	{
		if (!Shader) { return 0u; }
		const auto Hash = Shader->GetHash();
		return FCrc::MemCrc32(&Hash, sizeof(Hash));
	}

	/** A layout entry as 12 integers (the record's "layouts" and FWebGPUPrewarmDesc::LayoutWords) and back */
	constexpr int32 LayoutEntryWords = 12;
	void AppendLayoutWords(const WGPUBindGroupLayoutEntry& E, FString& Out)
	{
		Out += FString::Printf(TEXT("%u,%u,%u,%u,%llu,%u,%u,%u,%u,%u,%u,%u"), E.binding, uint32(E.visibility), uint32(E.buffer.type),
			E.buffer.hasDynamicOffset ? 1u : 0u, (unsigned long long)E.buffer.minBindingSize, uint32(E.sampler.type), uint32(E.texture.sampleType),
			uint32(E.texture.viewDimension), E.texture.multisampled ? 1u : 0u, uint32(E.storageTexture.access), uint32(E.storageTexture.format),
			uint32(E.storageTexture.viewDimension));
	}
	TArray<WGPUBindGroupLayoutEntry> LayoutFromWords(const TArray<uint32>& Words)
	{
		TArray<WGPUBindGroupLayoutEntry> Entries;
		for (int32 At = 0; At + LayoutEntryWords <= Words.Num(); At += LayoutEntryWords)
		{
			WGPUBindGroupLayoutEntry E = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
			E.binding = Words[At];
			E.visibility = WGPUShaderStage(Words[At + 1]);
			E.buffer.type = WGPUBufferBindingType(Words[At + 2]);
			E.buffer.hasDynamicOffset = Words[At + 3] != 0;
			E.buffer.minBindingSize = Words[At + 4];
			E.sampler.type = WGPUSamplerBindingType(Words[At + 5]);
			E.texture.sampleType = WGPUTextureSampleType(Words[At + 6]);
			E.texture.viewDimension = WGPUTextureViewDimension(Words[At + 7]);
			E.texture.multisampled = Words[At + 8] != 0;
			E.storageTexture.access = WGPUStorageTextureAccess(Words[At + 9]);
			// A warm list recorded with texture-formats-tier1 names formats a device without it cannot store to (Firefox
			// rejected the rg11b10ufloat layout of compute 348cd734): the stand-in the textures are made as
			E.storageTexture.format = WGPUTextureFormat(Words[At + 10]);
			if (!GWebGPU.bTier1Formats && E.storageTexture.format != WGPUTextureFormat_Undefined)
			{
				E.storageTexture.format = WebGPUCoreStorageFormat(E.storageTexture.format);
			}
			E.storageTexture.viewDimension = WGPUTextureViewDimension(Words[At + 11]);
			Entries.Add(E);
		}
		return Entries;
	}

	/** Whether a stage's uniform binding takes a dynamic offset on this device: the first PerStage uniform bindings of a stage,
	 *  in the order its layout lists them (binding order), take them (WebGPUBindGroups.cpp, the stage group's layout; PerStage
	 *  is 0 without the bind group cache). A recorded layout matches this device only where each of its uniform entries is
	 *  dynamic exactly when this says so, so one recorded under another count matches only where that count leaves the
	 *  stage the same */
	constexpr bool UniformTakesDynamicOffset(int32 UniformIndex, int32 PerStage)
	{
		return UniformIndex < PerStage;
	}
	static_assert(UniformTakesDynamicOffset(0, 5) && UniformTakesDynamicOffset(4, 5) && !UniformTakesDynamicOffset(5, 5)
		&& UniformTakesDynamicOffset(3, 4) && !UniformTakesDynamicOffset(4, 4) && !UniformTakesDynamicOffset(0, 0),
		"a stage's first PerStage uniform bindings take dynamic offsets: the 5th at 5, not the 6th; the 4th at 4, not the 5th; none at 0");

	/** Of the recorded list lines the game's prewarm hands to the RHI, those whose dynamic offsets are not the ones this device
	 *  gives their stages, each counted once as it runs, whatever else the RHI skips it for (StaleLayoutDynamicOffsets in
	 *  either stage of the line; printed by WebGPUPrewarmStats, which the game calls once none is waiting, WebGPUPendingPrewarms).
	 *  The game counts most lines it drops before handing them over (shaders not in this build, unusable lines, other lever
	 *  sets) in its own line */
	std::atomic<int32> GPrewarmOtherDynamicOffsets{0};

	/** The reasons a recorded layout is stale on this device (StaleRecordedLayout): a mask of every reason the layout has, so
	 *  the count of one reason does not depend on the order the reasons are tested in */
	enum EStaleLayout : uint32
	{
		StaleLayoutNone = 0,
		StaleLayoutFloatMultisampled = 1u << 0,
		StaleLayoutDynamicOffsets = 1u << 1,
		StaleLayoutStorage = 1u << 2,
	};

	/** StaleRecordedLayout's rule on Num words of recorded layout entries, for a device that gives a stage PerStage dynamic
	 *  offsets and allows StorageLimit storage buffers per stage (0 where the device reports no limit) */
	constexpr uint32 StaleRecordedLayoutReasons(const uint32* Words, int32 Num, int32 PerStage, uint32 StorageLimit)
	{
		uint32 Reasons = StaleLayoutNone;
		int32 NumUniform = 0;
		uint32 NumStorage = 0;
		for (int32 At = 0; At + LayoutEntryWords <= Num; At += LayoutEntryWords)
		{
			if (Words[At + 8] != 0 && Words[At + 6] == uint32(WGPUTextureSampleType_Float))
			{
				Reasons |= StaleLayoutFloatMultisampled;
			}
			const uint32 BufferType = Words[At + 2];
			const bool bRecordedDynamic = Words[At + 3] != 0;
			if (BufferType == uint32(WGPUBufferBindingType_Uniform))
			{
				if (bRecordedDynamic != UniformTakesDynamicOffset(NumUniform++, PerStage))
				{
					Reasons |= StaleLayoutDynamicOffsets;
				}
			}
			else if (bRecordedDynamic)
			{
				Reasons |= StaleLayoutDynamicOffsets;   // the RHI gives only uniform bindings dynamic offsets
			}
			if (BufferType == uint32(WGPUBufferBindingType_Storage) || BufferType == uint32(WGPUBufferBindingType_ReadOnlyStorage))
			{
				++NumStorage;
			}
		}
		if (StorageLimit != 0 && NumStorage > StorageLimit)
		{
			Reasons |= StaleLayoutStorage;
		}
		return Reasons;
	}
	// A dynamic and a fixed uniform buffer, a multisampled float texture (0 as its buffer type: no buffer), two storage
	// buffers and a storage buffer recorded with a dynamic offset, which no device here gives one: each reason is found
	// whatever else the layout has
	constexpr uint32 StaleLayoutTestEntries[] = {
		0, 0, uint32(WGPUBufferBindingType_Uniform), 1, 0, 0, 0, 0, 0, 0, 0, 0,
		1, 0, uint32(WGPUBufferBindingType_Uniform), 0, 0, 0, 0, 0, 0, 0, 0, 0,
		2, 0, 0, 0, 0, 0, uint32(WGPUTextureSampleType_Float), 0, 1, 0, 0, 0,
		3, 0, uint32(WGPUBufferBindingType_Storage), 0, 0, 0, 0, 0, 0, 0, 0, 0,
		4, 0, uint32(WGPUBufferBindingType_ReadOnlyStorage), 0, 0, 0, 0, 0, 0, 0, 0, 0,
		5, 0, uint32(WGPUBufferBindingType_Storage), 1, 0, 0, 0, 0, 0, 0, 0, 0 };
	static_assert(StaleRecordedLayoutReasons(StaleLayoutTestEntries, 2 * LayoutEntryWords, 1, 16) == StaleLayoutNone
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 2 * LayoutEntryWords, 2, 16) == StaleLayoutDynamicOffsets
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 2 * LayoutEntryWords, 0, 16) == StaleLayoutDynamicOffsets
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 5 * LayoutEntryWords, 1, 16) == StaleLayoutFloatMultisampled
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 5 * LayoutEntryWords, 2, 16) == uint32(StaleLayoutFloatMultisampled | StaleLayoutDynamicOffsets)
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 5 * LayoutEntryWords, 1, 1) == uint32(StaleLayoutFloatMultisampled | StaleLayoutStorage)
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 5 * LayoutEntryWords, 1, 0) == StaleLayoutFloatMultisampled
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 6 * LayoutEntryWords, 1, 16) == uint32(StaleLayoutFloatMultisampled | StaleLayoutDynamicOffsets)
		&& StaleRecordedLayoutReasons(StaleLayoutTestEntries, 6 * LayoutEntryWords, 1, 2) == uint32(StaleLayoutFloatMultisampled | StaleLayoutDynamicOffsets | StaleLayoutStorage),
		"a recorded layout's stale reasons: each one found whatever else the layout has");

	/** Why a recorded layout is stale on this device (EStaleLayout; StaleLayoutNone when it replays as recorded):
	 *  - StaleLayoutFloatMultisampled: recorded before multisampled float textures were laid out as unfilterable-float. Its
	 *    multisampled entry names float, which WebGPU rejects, and its signature is not the one a draw computes now, so a
	 *    pipeline prewarmed under it would never be used; the draw builds the pipeline itself.
	 *  - StaleLayoutDynamicOffsets: its dynamic offsets are not the ones this device gives its stage (UniformTakesDynamicOffset
	 *    with WebGPUDynamicUniformsPerStageInUse, entry by entry, and no entry but a uniform buffer takes one: a list recorded
	 *    or replayed where the per-stage count is another one, 4 where the adapter offers 8 or 9, the adapter's own half under
	 *    -WebGPUAdapterDynamicUniforms, none without the bind group cache). Its pipeline layout may be invalid on this
	 *    device, and this device's draws never compute its signature. A stage those counts leave the same replays as recorded.
	 *  - StaleLayoutStorage: more storage buffers than this device allows per stage (a list recorded where the limit is 16,
	 *    replayed on Chrome with an Apple GPU, which allows 10): this device runs the shader's gathered variant, whose layout
	 *    has fewer. */
	uint32 StaleRecordedLayout(const TArray<uint32>& Words)
	{
		return StaleRecordedLayoutReasons(Words.GetData(), Words.Num(), WebGPUDynamicUniformsPerStageInUse(), GWebGPU.Limits.maxStorageBuffersPerShaderStage);
	}

	/** The -WebGPUSubmit levers make uniform bindings dynamic or static, so the layouts differ by lever set: a record names its
	 *  set, and the replay (WasmPipelinePrewarm.cpp AddListLines) takes only lines of the default set, whose key is empty */
	const FString& LeverSet()
	{
		// The layout set, not the raw list. Only bgcache changes the layouts (uniform bindings take dynamic offsets);
		// the default set keeps the empty key the staged records carry. The per-stage dynamic-offset count is not in the key:
		// each line's layout is checked against this device's count when it is replayed (StaleRecordedLayout). The raw list
		// was read up to its first comma, so any explicit list keyed as "ring" and found no records: the prewarm was off in
		// every explicit-list arm
		static const FString Levers = SubmitLevers().bBindGroupCache ? FString() : FString(TEXT("nobgcache"));
		return Levers;
	}

	/** -WebGPUPipelineRecord: the recorded lines, taken by the game (WebGPUTakeRecordedPipelines says what they are) */
	struct FPipelineRecord
	{
		FCriticalSection Lock;
		TArray<FString> Lines;
	};
	FPipelineRecord& PipelineRecord()
	{
		static FPipelineRecord Record;
		return Record;
	}
	bool Recording()
	{
		static const bool bRecord = FParse::Param(FCommandLine::Get(), TEXT("WebGPUPipelineRecord"));
		return bRecord;
	}

	FString HashText(FRHIShader* Shader)
	{
		if (!Shader) { return FString(); }
		const auto Hash = Shader->GetHash();
		return BytesToHex(reinterpret_cast<const uint8*>(&Hash), sizeof(Hash));
	}

	/** Set by WebGPUPrewarmRenderPipeline around its FindOrCreateRenderPipeline call (executor only) */
	bool GInRenderPrewarm = false;
	/** Set with GInRenderPrewarm for an entry with unbound layouts (FWebGPUPrewarmDesc::bUnboundLayouts; executor only) */
	bool GInUnboundPrewarm = false;

	/** The pipeline's full description as one JSON line: what the game needs to recreate it (WebGPUPipelinePrewarm.h).
	 *  bUseWaits: the use being recorded (on the first record the draw that made the pipeline, on a record made again a later
	 *  draw) could not wait for it on a player's machine, where it would be made synchronously ("sync":1; where its soon window
	 *  applies, the desktop tier by default, pipeline_list.py keeps a pipeline such a use needed soon after READY in the list's
	 *  start-up part). UseSeconds: when that use came, on the records' clock ("t") */
	FString RecordLine(uint32 Key, const FGraphicsPipelineStateInitializer& Init, const FStageGroup (&Groups)[2], bool bUseWaits,
		double UseSeconds)
	{
		FExecState& S = Exec();
		FString Line = FString::Printf(TEXT("{\"key\":%u,\"vs\":\"%s\",\"ps\":\"%s\",\"prim\":%d,\"sig\":[%u,%u],\"depth\":%d,\"samples\":%u,\"colors\":["),
			Key, *HashText(Init.BoundShaderState.VertexShaderRHI), *HashText(Init.BoundShaderState.PixelShaderRHI), int32(Init.PrimitiveType),
			Groups[0].Signature, Groups[1].Signature, int32(S.DepthFormat), S.SampleCount);
		for (int32 Index = 0; Index < S.ColorFormats.Num(); ++Index)
		{
			Line += FString::Printf(TEXT("%s%d"), Index ? TEXT(",") : TEXT(""), int32(S.ColorFormats[Index]));
		}
		Line += TEXT("]");
		// The targets that were the back buffer (a mask by target index), drawn in the recording browser's canvas format: the
		// replay (WasmPipelinePrewarm.cpp) gives them this device's back-buffer format (UE-413628)
		if (S.BackBufferTargets != 0)
		{
			Line += FString::Printf(TEXT(",\"bb\":%u"), S.BackBufferTargets);
		}
		Line += TEXT(",\"elements\":[");
		if (FWebGPUVertexDeclaration* Declaration = static_cast<FWebGPUVertexDeclaration*>(Init.BoundShaderState.VertexDeclarationRHI))
		{
			for (int32 Index = 0; Index < Declaration->Elements.Num(); ++Index)
			{
				const FVertexElement& E = Declaration->Elements[Index];
				Line += FString::Printf(TEXT("%s[%d,%d,%d,%d,%d,%d]"), Index ? TEXT(",") : TEXT(""), int32(E.StreamIndex), int32(E.Offset), int32(E.Type),
					int32(E.AttributeIndex), int32(E.Stride), E.bUseInstanceIndex ? 1 : 0);
			}
		}
		Line += TEXT("]");
		if (FWebGPUBlendState* Blend = static_cast<FWebGPUBlendState*>(Init.BlendState))
		{
			const FBlendStateInitializerRHI& B = Blend->Initializer;
			Line += FString::Printf(TEXT(",\"blend\":[%d,%d"), B.bUseIndependentRenderTargetBlendStates ? 1 : 0, B.bUseAlphaToCoverage ? 1 : 0);
			for (int32 Index = 0; Index < MaxSimultaneousRenderTargets; ++Index)
			{
				const FBlendStateInitializerRHI::FRenderTarget& T = B.RenderTargets[Index];
				Line += FString::Printf(TEXT(",%d,%d,%d,%d,%d,%d,%d"), int32(T.ColorBlendOp), int32(T.ColorSrcBlend), int32(T.ColorDestBlend), int32(T.AlphaBlendOp),
					int32(T.AlphaSrcBlend), int32(T.AlphaDestBlend), int32(T.ColorWriteMask));
			}
			Line += TEXT("]");
		}
		if (FWebGPURasterizerState* Raster = static_cast<FWebGPURasterizerState*>(Init.RasterizerState))
		{
			const FRasterizerStateInitializerRHI& R = Raster->Initializer;
			Line += FString::Printf(TEXT(",\"raster\":[%d,%d,%d,%d,%.9g,%.9g]"), int32(R.FillMode), int32(R.CullMode), int32(R.DepthClipMode), R.bAllowMSAA ? 1 : 0,
				R.DepthBias, R.SlopeScaleDepthBias);
		}
		if (FWebGPUDepthStencilState* Depth = static_cast<FWebGPUDepthStencilState*>(Init.DepthStencilState))
		{
			const FDepthStencilStateInitializerRHI& D = Depth->Initializer;
			Line += FString::Printf(TEXT(",\"ds\":[%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d]"), D.bEnableDepthWrite ? 1 : 0, int32(D.DepthTest),
				D.bEnableFrontFaceStencil ? 1 : 0, int32(D.FrontFaceStencilTest), int32(D.FrontFaceStencilFailStencilOp), int32(D.FrontFaceDepthFailStencilOp),
				int32(D.FrontFacePassStencilOp), D.bEnableBackFaceStencil ? 1 : 0, int32(D.BackFaceStencilTest), int32(D.BackFaceStencilFailStencilOp),
				int32(D.BackFaceDepthFailStencilOp), int32(D.BackFacePassStencilOp), int32(D.StencilReadMask), int32(D.StencilWriteMask));
		}
		// Both stages' layouts as created (dynamic flags included), for a prewarm whose unbound layout differs
		Line += TEXT(",\"layouts\":[");
		for (int32 Stage = 0; Stage < 2; ++Stage)
		{
			Line += Stage ? TEXT(",[") : TEXT("[");
			if (const TArray<WGPUBindGroupLayoutEntry>* Entries = LayoutEntriesFor(Groups[Stage].Signature))
			{
				for (int32 Index = 0; Index < Entries->Num(); ++Index)
				{
					if (Index) { Line += TEXT(","); }
					AppendLayoutWords((*Entries)[Index], Line);
				}
			}
			Line += TEXT("]");
		}
		// Each stage's storage texture formats, which pick the module variant
		Line += TEXT("],\"storage\":[");
		for (int32 Stage = 0; Stage < 2; ++Stage)
		{
			Line += Stage ? TEXT(",[") : TEXT("[");
			for (int32 Index = 0; Index < Groups[Stage].StorageFormats.Num(); ++Index)
			{
				Line += FString::Printf(TEXT("%s%u,%u"), Index ? TEXT(",") : TEXT(""), Groups[Stage].StorageFormats[Index].Key, uint32(Groups[Stage].StorageFormats[Index].Value));
			}
			Line += TEXT("]");
		}
		Line += FString::Printf(TEXT("]%s,\"levers\":\"%s\",\"t\":%.3f}"), bUseWaits ? TEXT(",\"sync\":1") : TEXT(""), *LeverSet(),
			UseSeconds);
		return Line;
	}

	/** A compute pipeline's description as one JSON line (WebGPUPrewarmComputePipeline); UseSeconds: when the dispatch that
	 *  needed it came, on the records' clock ("t") */
	FString RecordComputeLine(uint32 Key, FWebGPUShaderData* CS, const FStageGroup& Group, double UseSeconds)
	{
		FString Line = FString::Printf(TEXT("{\"key\":%u,\"cs\":\"%s\",\"sig\":%u,\"layout\":["), Key, *HashText(CS->RHIShader), Group.Signature);
		if (const TArray<WGPUBindGroupLayoutEntry>* Entries = LayoutEntriesFor(Group.Signature))
		{
			for (int32 Index = 0; Index < Entries->Num(); ++Index)
			{
				if (Index) { Line += TEXT(","); }
				AppendLayoutWords((*Entries)[Index], Line);
			}
		}
		Line += TEXT("],\"storage\":[");
		for (int32 Index = 0; Index < Group.StorageFormats.Num(); ++Index)
		{
			Line += FString::Printf(TEXT("%s%u,%u"), Index ? TEXT(",") : TEXT(""), Group.StorageFormats[Index].Key, uint32(Group.StorageFormats[Index].Value));
		}
		// The entry point, so a list can be checked against the shaders expected (a game's shaders and others), and
		// "sync":1: a dispatch does not wait for its pipeline to compile on its own: FindOrCreateComputePipeline makes a missing
		// one synchronously, so the frame waits for that compile
		Line += FString::Printf(TEXT("],\"entry\":\"%hs\",\"sync\":1,\"levers\":\"%s\",\"t\":%.3f}"), *CS->EntryPoint, *LeverSet(),
			UseSeconds);
		return Line;
	}

	/** Compute prewarm statistics */
	std::atomic<int32> GComputeQueued{0};
	std::atomic<int32> GComputeCreated{0};
	std::atomic<int32> GComputeReady{0};
	std::atomic<int32> GComputeLate{0};      // a dispatch arrived first and made the pipeline synchronously
	std::atomic<int32> GComputeSkipped{0};   // no shader module, a recorded layout stale on this device (StaleRecordedLayout), or over the device's workgroup size limits (not created)

	uint32 ComputeKey(FWebGPUShaderData* CS, const FStageGroup& Group)
	{
		const uint32 ShaderKey = ShaderKeyOf(CS->RHIShader);
		const uint32 Key = FCrc::MemCrc32(&ShaderKey, sizeof(ShaderKey), 0x5EED);
		return FCrc::MemCrc32(&Group.Signature, sizeof(uint32), Key);
	}

	/** The compute pipeline for a group whose layout is made: synchronous or async (the callback fills Entry->Compute) */
	WGPUComputePipelineDescriptor ComputeDesc(FWebGPUShaderData* CS, const FStageGroup& Group, WGPUBindGroupLayout (&Layouts)[2], WGPUPipelineLayout& OutLayout)
	{
		WGPUPipelineLayoutDescriptor LayoutDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
		LayoutDesc.bindGroupLayoutCount = 1;
		LayoutDesc.bindGroupLayouts = Layouts;
		OutLayout = wgpuDeviceCreatePipelineLayout(GWebGPU.Device, &LayoutDesc);
		WGPUComputePipelineDescriptor Desc = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
		Desc.layout = OutLayout;
		Desc.compute.module = ModuleFor(CS, Group);
		Desc.compute.entryPoint = WGPUStringView{ *CS->EntryPoint, size_t(CS->EntryPoint.Len()) };
		return Desc;
	}

	/** -WebGPUPipelineTimes, one line per async pipeline when its callback arrives: what it is (render: the vertex and
	 *  pixel entry points; compute: the entry point), when it was asked for and how long it took (whole launches
	 *  where every warm-cache pipeline took 3x longer) */
	bool PipelineTimes()
	{
		static const bool bTimes = FParse::Param(FCommandLine::Get(), TEXT("WebGPUPipelineTimes"));
		return bTimes;
	}
	struct FTimedRequest { double StartS = 0.0; FAnsiString What; };
	TMap<uint32, FTimedRequest>& TimedRequests()   // executor
	{
		static TMap<uint32, FTimedRequest> Requests;
		return Requests;
	}
	void TimeRequest(uint32 Key, const char* Kind, const FAnsiString& First, const FAnsiString& Second)
	{
		if (!PipelineTimes()) { return; }
		FTimedRequest& R = TimedRequests().Add(Key);
		R.StartS = FPlatformTime::Seconds();
		R.What = FAnsiString(Kind) + " " + First + (Second.Len() ? FAnsiString("/") + Second : FAnsiString());
	}
	void TimeCallback(uint32 Key, bool bOk)
	{
		if (!PipelineTimes()) { return; }
		FTimedRequest R;
		if (!TimedRequests().RemoveAndCopyValue(Key, R)) { return; }
		UE_LOGF(LogWebGPU, Display, "WebGPU pipeline time: %hs key %08x asked at %.3f s, %.1f ms%hs", *R.What, Key, R.StartS - GStartTime,
			(FPlatformTime::Seconds() - R.StartS) * 1000.0, bOk ? "" : " (failed)");
	}

	/** Prewarm statistics (WebGPUPrewarmStats) */
	std::atomic<int32> GPrewarmQueued{0};
	std::atomic<int32> GPrewarmCreated{0};
	std::atomic<int32> GPrewarmSkipped{0};
	std::atomic<int32> GPrewarmNoModule{0};
	std::atomic<int32> GPrewarmVertexMismatch{0};
	std::atomic<int32> GPrewarmPixelMismatch{0};
	std::atomic<int32> GPrewarmRebuiltLayouts{0};
	std::atomic<int32> GPrewarmUnboundQueued{0};    // entries with unbound layouts (PSO cache): queued, created, skipped, drawn
	std::atomic<int32> GPrewarmUnboundCreated{0};
	std::atomic<int32> GPrewarmUnboundStorage{0};
	std::atomic<int32> GPrewarmUnboundDrawn{0};
	std::atomic<int32> GPrewarmDrawn{0};          // pipelines a prewarm created (list or PSO cache) that a draw asked for since
	std::atomic<int32> GDrawCreated{0};           // render pipelines a draw created (not in the cache: no prewarm made its key)

	WGPUPrimitiveTopology Topology(EPrimitiveType Type)
	{
		switch (Type)
		{
		case PT_TriangleStrip: return WGPUPrimitiveTopology_TriangleStrip;
		case PT_LineList: return WGPUPrimitiveTopology_LineList;
		case PT_PointList: return WGPUPrimitiveTopology_PointList;
		default: return WGPUPrimitiveTopology_TriangleList;
		}
	}

	/**
	 * Pipelines whose creation fails validation. WebGPU returns an object even then, an invalid one: set in a pass, it invalidates
	 * the command buffer it is recorded in, so every pass of that submission is dropped ("[Invalid ComputePipeline] is invalid due
	 * to a previous error" at SetPipeline, then "[Invalid CommandBuffer]" at Queue.Submit), and a cached one does so every frame.
	 * A device below a limit a shader needs (workgroup storage, sampled textures or samplers per stage) or without a storage format
	 * a shader writes does this (storage buffers over the per-stage limit are skipped before a layout is made: WebGPUBindGroups.cpp). Each synchronous creation runs in validation, internal and out-of-memory error scopes (an internal or out-of-memory
	 * error is always marked: it leaves an invalid object, which is released); a failed pipeline,
	 * synchronous or asynchronous, marks its cache entry (logged once), and its draws and dispatches are skipped from then on, so
	 * later command buffers stay valid. Only the frames recorded before the scope's answer arrives can still carry it.
	 * A compute shader whose cooked workgroup size exceeds the device's workgroup size or invocation limits is not created at all
	 * (ExceedsWorkgroupSizeLimits): its entry is marked failed and its dispatches are skipped whatever this variable says.
	 */
	TAutoConsoleVariable<int32> CVarSkipFailedPipelines(
		TEXT("r.WebGPU.SkipFailedPipelines"), 1,
		TEXT("1: a pipeline whose creation failed validation is marked and its draws and dispatches are skipped (logged once:")
		TEXT(" WEBGPU pipeline failed). 0: failed pipelines are bound as before, and each command buffer they are set in fails.")
		TEXT(" A compute pipeline over the device's workgroup size limits is never created, so it is skipped either way.")
		TEXT(" -WebGPUSkipFailedPipelines=0 sets 0 from the command line (Shipping keeps the command line)."),
		ECVF_Default);

	TAutoConsoleVariable<FString> CVarTestFailPipeline(
		TEXT("r.WebGPU.TestFailPipeline"), TEXT(""),
		TEXT("Test: the compute pipelines of this entry point are created with an entry point their module lacks, so their creation")
		TEXT(" fails validation (the failed-pipeline path). -WebGPUTestFailPipeline=<entry point> sets it from the command line, in")
		TEXT(" effect before the first pipeline is created, also in Shipping."),
		ECVF_Default);

	/** The test switches are read from the command line too: -dpcvars and ini overrides are compiled out of Shipping, and a cvar
	 *  set by a console command after start-up comes after the prewarm has made the pipelines */
	FString TestFailEntry()
	{
		static const FString FromCommandLine = []() { FString Value; FParse::Value(FCommandLine::Get(), TEXT("WebGPUTestFailPipeline="), Value); return Value; }();
		const FString Name = CVarTestFailPipeline.GetValueOnAnyThread();
		return Name.IsEmpty() ? FromCommandLine : Name;
	}

	bool SkipFailedPipelines()
	{
		static const bool bOffFromCommandLine = []() { int32 Value = 1; FParse::Value(FCommandLine::Get(), TEXT("WebGPUSkipFailedPipelines="), Value); return Value == 0; }();
		return !bOffFromCommandLine && CVarSkipFailedPipelines.GetValueOnAnyThread() != 0;
	}

	/** At the first compute pipeline creation: one line when a test setting is in effect (LocalPrint too, the page console) */
	void LogPipelineTestSettingsOnce()
	{
		static bool bLogged = false;
		if (bLogged)
		{
			return;
		}
		bLogged = true;
		const FString Entry = TestFailEntry();
		if (!Entry.IsEmpty() || !SkipFailedPipelines())
		{
			const FString Line = FString::Printf(TEXT("WEBGPU test: failing pipelines with entry %s%s"), Entry.IsEmpty() ? TEXT("(none)") : *Entry,
				SkipFailedPipelines() ? TEXT("") : TEXT("; failed pipelines bound (r.WebGPU.SkipFailedPipelines 0)"));
			UE_LOGF(LogWebGPU, Display, "%ls", *Line);
			FPlatformMisc::LocalPrint(*(Line + TEXT("\n")));
		}
	}

	/** r.WebGPU.TestFailPipeline: a compute pipeline of that entry point names an entry point its module lacks */
	void TestFail(const FWebGPUShaderData* CS, WGPUComputePipelineDescriptor& Desc)
	{
		LogPipelineTestSettingsOnce();
		const FString Name = TestFailEntry();
		if (!Name.IsEmpty() && CS && FString(ANSI_TO_TCHAR(*CS->EntryPoint)) == Name)
		{
			Desc.compute.entryPoint = WGPUStringView{ "TestFailPipelineMissingEntryPoint", WGPU_STRLEN };
		}
	}

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarTestPipelineInternalError(
		TEXT("r.WebGPU.Test.PipelineInternalError"), 0,
		TEXT("Test (not in Shipping, web only): the Nth synchronous pipeline creation (render or compute, counted from when this")
		TEXT(" is set) returns an invalid pipeline and reports an internal error, as a browser does when the compile fails in its")
		TEXT(" GPU process (the page's WebGPU device is wrapped: WebGPUTestArmPipelineInternalError). 0: off."),
		ECVF_Default);
#endif

	/** Executor, before the error scopes of a synchronous creation are pushed: r.WebGPU.Test.PipelineInternalError picks this
	 *  creation (logged), and the page's next create call returns an invalid pipeline with an internal error */
	void TestArmPipelineInternalError(const TCHAR* What)
	{
#if !UE_BUILD_SHIPPING
		static int32 ArmedFor = 0;
		static int32 Seen = 0;
		const int32 Nth = CVarTestPipelineInternalError.GetValueOnAnyThread();
		if (Nth != ArmedFor)
		{
			ArmedFor = Nth;
			Seen = 0;
		}
		if (Nth <= 0 || ++Seen != Nth)
		{
			return;
		}
#if PLATFORM_WASM
		const FString Line = FString::Printf(TEXT("WEBGPU test: synchronous pipeline creation %d (%s) gets an injected internal error"), Nth, What);
		UE_LOGF(LogWebGPU, Display, "%ls", *Line);
		FPlatformMisc::LocalPrint(*(Line + TEXT("\n")));
		WebGPUTestArmPipelineInternalError();
#else
		UE_LOGF(LogWebGPU, Warning, "r.WebGPU.Test.PipelineInternalError: injected internal errors are web only; %ls is created as usual", What);
#endif
#endif
	}

	enum class EPipelineKind : uint8 { Render, Compute };

	/** Executor: the pipeline of Key failed validation (marked: r.WebGPU.SkipFailedPipelines), or its creation reported an internal or
	 *  out-of-memory error (Type; always marked: the object is invalid), or bDeviceLimit: it was not created because the shader
	 *  exceeds the device's limits (always marked: there is nothing to bind). Logged once. A marked entry keeps no pipeline object:
	 *  it is released, and the pass state and render bundles that hold it forget it, so nothing binds it again and it is not
	 *  created again */
	void MarkFailed(uint32 Key, EPipelineKind Kind, const FString& What, WGPUStringView Message, bool bDeviceLimit = false, bool bNoPipeline = false,
		WGPUErrorType Type = WGPUErrorType_Validation)
	{
		FCachedPipeline* Cached = Pipelines().Find(Key);
		if (!Cached)
		{
			return;
		}
		const TCHAR* TypeText = Type == WGPUErrorType_Internal ? TEXT("internal error: ") : Type == WGPUErrorType_OutOfMemory ? TEXT("out of memory: ") : TEXT("");
		const FString Text = TypeText + WebGPUToString(Message).Replace(TEXT("\n"), TEXT(" "));
		if (Kind == EPipelineKind::Render && Cached->bPrewarm)
		{
			// A prewarmed render pipeline (a record from another build, a storage format the record lacks) leaves the cache, as an
			// asynchronous prewarm failure does, so the draw that needs it builds its own with its real bindings
			UE_LOGF(LogWebGPU, Warning, "WebGPU prewarmed render pipeline %08x (%ls) failed validation: %ls; it left the cache", Key, *What, *Text);
			if (Cached->Render)
			{
				if (Exec().BoundPipeline == Cached->Render)
				{
					Exec().BoundPipeline = nullptr;
				}
				ForgetBundlesUsing(Cached->Render);   // a render bundle that set it goes with it
				wgpuRenderPipelineRelease(Cached->Render);
			}
			Pipelines().Remove(Key);
			return;
		}
		if (Cached->bFailed)
		{
			return;
		}
		// An entry with no pipeline object has nothing to bind; an internal or out-of-memory error leaves an invalid one, which no
		// command buffer may set whatever r.WebGPU.SkipFailedPipelines says
		Cached->bFailed = SkipFailedPipelines() || bDeviceLimit || bNoPipeline || Type != WGPUErrorType_Validation;
		if (Cached->bFailed && Cached->Render)
		{
			if (Exec().BoundPipeline == Cached->Render)
			{
				Exec().BoundPipeline = nullptr;   // a later pipeline at the same address must still be set
			}
			ForgetBundlesUsing(Cached->Render);   // a render bundle that set it goes with it
			wgpuRenderPipelineRelease(Cached->Render);
			Cached->Render = nullptr;
		}
		if (Cached->bFailed && Cached->Compute)
		{
			wgpuComputePipelineRelease(Cached->Compute);
			Cached->Compute = nullptr;
		}
		if (Cached->bFailed)
		{
			Cached->bPending = false;   // a prewarm still in flight for it releases its pipeline instead of installing it in a failed entry
		}
		static TSet<uint32> Logged;
		if (Logged.Contains(Key))
		{
			return;
		}
		Logged.Add(Key);
		const bool bCompute = Kind == EPipelineKind::Compute;
		const FString Line = FString::Printf(TEXT("WEBGPU pipeline failed: %s %08x (%s): %s; its %s %s"), bCompute ? TEXT("compute") : TEXT("render"), Key,
			What.IsEmpty() ? TEXT("-") : *What, *Text, bCompute ? TEXT("dispatches") : TEXT("draws"),
			Cached->bFailed ? TEXT("are skipped") : TEXT("still bind it (r.WebGPU.SkipFailedPipelines 0)"));
		UE_LOGF(LogWebGPU, Warning, "%ls", *Line);
		FPlatformMisc::LocalPrint(*(Line + TEXT("\n")));   // Shipping: the page console
#if PLATFORM_WASM
		// and the page's hook, which may start the forward tier or stop with a message (wasm-play.js)
		const FTCHARToUTF8 EntryText(*What);
		const FTCHARToUTF8 MessageText(*Text);
		WebGPUCallPagePipelineFailed(bCompute ? 1 : 0, EntryText.Get(), MessageText.Get(), (GWebGPU.bSM5 || GWebGPU.bMobileDeferred) ? 1 : 0, bDeviceLimit ? 1 : 0,
			GWebGPU.bSM5 ? 2 : GWebGPU.bMobileDeferred ? 1 : 0);
#endif
	}

	/** The compute shader's workgroup size (its cooked header) exceeds the device's limits on workgroup size or invocations per
	 *  workgroup, so its pipeline cannot be created. OutWhy names the sizes and limits */
	bool ExceedsWorkgroupSizeLimits(const FWebGPUShaderData* CS, FString& OutWhy)
	{
		if (!CS || !CS->View.Header)
		{
			return false;
		}
		const uint32* Size = CS->View.Header->WorkgroupSize;
		const WGPULimits& L = GWebGPU.Limits;
		const uint64 Invocations = uint64(Size[0]) * Size[1] * Size[2];
		const bool bSize = (L.maxComputeWorkgroupSizeX && Size[0] > L.maxComputeWorkgroupSizeX) || (L.maxComputeWorkgroupSizeY && Size[1] > L.maxComputeWorkgroupSizeY)
			|| (L.maxComputeWorkgroupSizeZ && Size[2] > L.maxComputeWorkgroupSizeZ);
		const bool bInvocations = L.maxComputeInvocationsPerWorkgroup && Invocations > L.maxComputeInvocationsPerWorkgroup;
		if (!bSize && !bInvocations)
		{
			return false;
		}
		OutWhy = FString::Printf(TEXT("workgroup_size(%u, %u, %u) exceeds the device's limits (%u, %u, %u; %u invocations); not created"), Size[0], Size[1], Size[2],
			L.maxComputeWorkgroupSizeX, L.maxComputeWorkgroupSizeY, L.maxComputeWorkgroupSizeZ, L.maxComputeInvocationsPerWorkgroup);
		return true;
	}

	/** Executor: the compute pipeline of Key exceeds the device's workgroup size limits: its entry (added if missing) is marked
	 *  failed without a pipeline being created, so it is never bound */
	FCachedPipeline* MarkOverWorkgroupLimits(uint32 Key, const FWebGPUShaderData* CS, const FStageGroup& Group, const FString& Why)
	{
		FCachedPipeline* Cached = Pipelines().Find(Key);
		if (!Cached)
		{
			FCachedPipeline Failed;
			Failed.Layouts[0] = Group.Layout ? Group.Layout : EmptyLayout();
			Cached = &Pipelines().Add(Key, Failed);
		}
		const FTCHARToUTF8 WhyText(*Why);
		MarkFailed(Key, EPipelineKind::Compute, CS ? FString(ANSI_TO_TCHAR(*CS->EntryPoint)) : FString(), WGPUStringView{ WhyText.Get(), size_t(WhyText.Length()) }, true);
		return Cached;
	}

	/** A compute prewarm's failure, held until a dispatch needs the kernel (a record lists kernels this run may never dispatch) */
	struct FHeldFailure
	{
		FString What;
		FString Text;
		bool bDeviceLimit = false;
	};

	/** Executor: compute prewarms that failed validation or exceed the device's workgroup limits, by pipeline key */
	TMap<uint32, FHeldFailure>& HeldFailures()
	{
		static TMap<uint32, FHeldFailure> Map;
		return Map;
	}

	/** Executor: a compute prewarm of Key failed (validation, or bDeviceLimit: not created). Its entry stays, marked, so a dispatch
	 *  skips it instead of creating it again and binding it before its error scope answers; nothing is logged or reported until
	 *  a dispatch needs it (ReportHeldFailure) */
	void HoldFailure(uint32 Key, const FStageGroup& Group, const FString& What, const FString& Text, bool bDeviceLimit)
	{
		FCachedPipeline* Cached = Pipelines().Find(Key);
		if (!Cached)
		{
			FCachedPipeline Failed;
			Failed.Layouts[0] = Group.Layout ? Group.Layout : EmptyLayout();
			Cached = &Pipelines().Add(Key, Failed);
		}
		Cached->bPending = false;
		Cached->bFailed = true;
		HeldFailures().Add(Key, FHeldFailure{ What, Text, bDeviceLimit });
	}

	/** Executor: the first dispatch that needs the held failure of Key logs it and tells the page, once */
	void ReportHeldFailure(uint32 Key, FCachedPipeline& Cached)
	{
		FHeldFailure Held;
		if (!HeldFailures().RemoveAndCopyValue(Key, Held))
		{
			return;
		}
		const FTCHARToUTF8 Text(*Held.Text);
		Cached.bFailed = false;   // MarkFailed marks (and logs) only an entry not marked yet; it marks this one again (no pipeline)
		MarkFailed(Key, EPipelineKind::Compute, Held.What, WGPUStringView{ Text.Get(), size_t(Text.Length()) }, Held.bDeviceLimit, true);
	}

	/** A synchronous creation at a draw or a dispatch, for its timing line: the pipeline as the -WebGPUPipelineTimes lines name it
	 *  (compute <entry>, render <VS>/<PS>), why it could not be made asynchronously, when the create call started and how long the
	 *  call itself took */
	struct FSyncCreation
	{
		bool bTimed = false;   // a creation at a draw or a dispatch (not a prewarm): it has a timing line
		FString Name;
		FString Why;
		double StartS = 0.0;
		double CallMs = 0.0;
		int32 OthersWaiting = 0;   // other first-use creations whose scope had not answered when this one was issued
	};

	/** A synchronous creation slower than this logs its timing line (without -WebGPUPipelineTimes, where every one does). 50 ms
	 *  is three frames at 60 Hz, a stall a player sees, while a creation the browser answers from its caches takes a few ms; the
	 *  line is for the creations that can hold a frame or a loading screen (a pipeline the prewarm list lacks) */
	constexpr double SlowSyncCreationMs = 50.0;

	/** Executor: first-use creations whose validation scope has not answered yet */
	int32 GSyncCreationsUnanswered = 0;

	/** Executor, right before the create call of a first-use creation: counts it as unanswered and, with -WebGPUPipelineTimes, says
	 *  what is about to be created (a call that never returns, or a scope that never answers, then still has its line) */
	void BeginSyncCreation(FSyncCreation& Sync, uint32 Key)
	{
		Sync.bTimed = true;
		Sync.OthersWaiting = GSyncCreationsUnanswered++;
		if (PipelineTimes())
		{
			UE_LOGF(LogWebGPU, Display, "WebGPU pipeline creating at first use: %ls key %08x (%ls); %d others waiting", *Sync.Name, Key, *Sync.Why,
				Sync.OthersWaiting);
		}
		Sync.StartS = FPlatformTime::Seconds();
	}

	struct FCreationScope
	{
		uint32 Key;
		EPipelineKind Kind;
		FString What;
		FSyncCreation Sync;   // Sync.bTimed is false when no timing line is wanted
		int32 Unanswered = 0;   // the creation's scopes whose pop has not called back
		bool bFailed = false;   // a scope reported an error (the first one marked the entry)
		WGPUPopErrorScopeStatus NoAnswer = WGPUPopErrorScopeStatus_Success;   // a pop that did not answer, else Success
	};

	/** The error filters a synchronous creation runs in, pushed in this order (popped in reverse). A browser reports a pipeline
	 *  whose compile fails in its GPU process as an internal error (WebKit, a failed Metal compile) and one it cannot allocate as
	 *  out of memory; neither reaches a validation scope, and both leave an invalid pipeline whose every command buffer fails */
	constexpr WGPUErrorFilter CreationScopeFilters[] = { WGPUErrorFilter_OutOfMemory, WGPUErrorFilter_Internal, WGPUErrorFilter_Validation };

	/** Executor, right before a synchronous create call: pushes its error scopes (PopCreationScope pops them) */
	void PushCreationScopes()
	{
		for (const WGPUErrorFilter Filter : CreationScopeFilters)
		{
			wgpuDevicePushErrorScope(GWebGPU.Device, Filter);
		}
	}

	/** Pops the error scopes a synchronous creation ran in (PushCreationScopes): the first error, of any type, marks the cache entry
	 *  of Key. With Sync, the last answer also ends the creation's timing line: a browser can return from the create call at once and compile later, so the line
	 *  gives the call's own time and when the validation scope answered. That answer comes after the GPU work queued ahead of it
	 *  (and, on the web, after the executor returns to the browser), so it is an upper bound for this pipeline: with no other
	 *  first-use creation waiting it is this pipeline's own, with others waiting the times overlap. Native Dawn compiles inside
	 *  the call, so there the line is decided by the call's time alone */
	void PopCreationScope(uint32 Key, EPipelineKind Kind, const FString& What, FSyncCreation&& Sync = FSyncCreation())
	{
		FCreationScope* Shared = new FCreationScope{ Key, Kind, What, MoveTemp(Sync) };
		Shared->Unanswered = int32(UE_ARRAY_COUNT(CreationScopeFilters));
		WGPUPopErrorScopeCallbackInfo Info = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
		Info.mode = UE::WebGPU::WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
		Info.userdata1 = Shared;
		Info.callback = [](WGPUPopErrorScopeStatus Status, WGPUErrorType Type, WGPUStringView Message, void* User1, void*)
		{
			FCreationScope* Scope = static_cast<FCreationScope*>(User1);
			GWebGPUExecutor.EndAsync();
			if (Status == WGPUPopErrorScopeStatus_Success && Type != WGPUErrorType_NoError && !Scope->bFailed)
			{
				// The first error of any of the scopes marks the entry, at once: the frames recorded from here skip it
				Scope->bFailed = true;
				MarkFailed(Scope->Key, Scope->Kind, Scope->What, Message, false, false, Type);
			}
			if (Status != WGPUPopErrorScopeStatus_Success)
			{
				Scope->NoAnswer = Status;
			}
			if (--Scope->Unanswered > 0)
			{
				return;
			}
			const TUniquePtr<FCreationScope> Last(Scope);   // the last of the creation's scopes: its timing line, then it goes
			Status = Scope->NoAnswer;
			Type = Scope->bFailed ? WGPUErrorType_Unknown : WGPUErrorType_NoError;
			if (Scope->Sync.bTimed)
			{
				--GSyncCreationsUnanswered;
				const double AnsweredMs = (FPlatformTime::Seconds() - Scope->Sync.StartS) * 1000.0;
#if PLATFORM_WASM
				const bool bSlow = Scope->Sync.CallMs >= SlowSyncCreationMs || AnsweredMs >= SlowSyncCreationMs;
#else
				const bool bSlow = Scope->Sync.CallMs >= SlowSyncCreationMs;   // native Dawn compiles inside the call
#endif
				if ((PipelineTimes() || bSlow) && Status == WGPUPopErrorScopeStatus_Success)
				{
					UE_LOGF(LogWebGPU, Display, "WebGPU pipeline made at first use: %ls key %08x (%ls) at %.3f s: call %.1f ms, validation scope answered after %.1f ms (includes queued GPU work; %d others waiting)%hs",
						*Scope->Sync.Name, Scope->Key, *Scope->Sync.Why, Scope->Sync.StartS - GStartTime, Scope->Sync.CallMs, AnsweredMs,
						Scope->Sync.OthersWaiting, Type != WGPUErrorType_NoError ? " (failed)" : "");
				}
				else if (PipelineTimes() || bSlow)
				{
					// No answer: the pop was cancelled (a lost device, the instance shut down) or could not run. The time is until then,
					// not a compile time
					UE_LOGF(LogWebGPU, Display, "WebGPU pipeline made at first use: %ls key %08x (%ls) at %.3f s: call %.1f ms, validation scope never answered (%hs after %.1f ms; %d others waiting)",
						*Scope->Sync.Name, Scope->Key, *Scope->Sync.Why, Scope->Sync.StartS - GStartTime, Scope->Sync.CallMs,
						Status == WGPUPopErrorScopeStatus_CallbackCancelled ? "cancelled" : "the pop failed", AnsweredMs, Scope->Sync.OthersWaiting);
				}
			}
		};
		for (int32 Index = 0; Index < int32(UE_ARRAY_COUNT(CreationScopeFilters)); ++Index)
		{
			GWebGPUExecutor.BeginAsync();   // native Dawn: the executor polls ProcessEvents while a pop is outstanding
			wgpuDevicePopErrorScope(GWebGPU.Device, Info);
		}
	}

	/** A synchronous compute pipeline creation at a dispatch, in its error scopes (PushCreationScopes); Why: why it is synchronous (its timing
	 *  line) */
	WGPUComputePipeline CreateComputeChecked(uint32 Key, const FWebGPUShaderData* CS, WGPUComputePipelineDescriptor Desc, const TCHAR* Why)
	{
		TestFail(CS, Desc);
		TestArmPipelineInternalError(TEXT("compute"));
		PushCreationScopes();
		FSyncCreation Sync;
		Sync.Name = FString(TEXT("compute ")) + (CS ? FString(ANSI_TO_TCHAR(*CS->EntryPoint)) : FString(TEXT("-")));
		Sync.Why = Why;
		BeginSyncCreation(Sync, Key);
		WGPUComputePipeline Pipeline = wgpuDeviceCreateComputePipeline(GWebGPU.Device, &Desc);
		Sync.CallMs = (FPlatformTime::Seconds() - Sync.StartS) * 1000.0;
		PopCreationScope(Key, EPipelineKind::Compute, CS ? FString(ANSI_TO_TCHAR(*CS->EntryPoint)) : FString(), MoveTemp(Sync));
		return Pipeline;
	}

	/** Prewarm pipelines compiling at once. With no cap the browser's GPU main thread parses every module of the list in one
	 *  burst at engine init, and the page's frames stop while it does (Lyra's L_Expanse, desktop tier, first visit on an
	 *  NVIDIA L4 with Chrome 157: 390 modules, 3.7 s without a frame). With 16 in flight the same start reached READY 2.8 s
	 *  sooner, its longest frame was 1.6 s and its render pipelines were ready 0.2 s after the request instead of 2.0 s
	 *  (median); 8 in flight left modules and skipped draws for after READY, 32 was close to 16 */
	TAutoConsoleVariable<int32> CVarPrewarmMaxInFlight(
		TEXT("r.WebGPU.PrewarmMaxInFlight"), 16,
		TEXT("Prewarm pipelines (WebGPUPrewarmRenderPipeline, WebGPUPrewarmComputePipeline) compiling at once; the others wait,")
		TEXT(" compute ones first, and start as earlier ones finish. Draw-time pipelines are neither counted nor held. 0: no cap"),
		ECVF_Default);

	/** WasmForge Wave 3: Caps prewarm dispatches launched per PumpPrewarms tick on domestic GPUs to avoid 2s TDR / GPU-process resets. */
	TAutoConsoleVariable<int32> CVarDomesticPrewarmBatchLimit(
		TEXT("r.WebGPU.DomesticPrewarmBatchLimit"), -1,
		TEXT("Max prewarm pipelines launched per pump tick on domestic GPUs (-1: auto = 8 in domestic mode, 0: unlimited, >0: explicit limit)."),
		ECVF_Default);

	/** The waiting prewarms in list order, [0] compute and [1] render (executor only) */
	TArray<TUniqueFunction<void()>> GPrewarmBacklog[2];
	int32 GPrewarmBacklogNext[2] = { 0, 0 };
	bool GPrewarmPumping = false;
	bool GPrewarmHeld = false;   // a prewarm has waited for a slot since the backlog was last empty
	/** Prewarm pipelines created asynchronously whose callback has not run (written on the executor only) */
	std::atomic<int32> GPrewarmInFlight{0};
	std::atomic<int32> GPrewarmInFlightPeak{0};
	/** Prewarms handed over (WebGPUPrewarmRenderPipeline, WebGPUPrewarmComputePipeline) whose Work has not returned: on their
	 *  way to the executor, waiting for a slot or running. Raised by the caller, lowered as the Work returns, after its counts
	 *  and its async creation's place in the pending counts (WebGPUPendingPrewarms) */
	std::atomic<int32> GPrewarmsWaiting{0};

	/** Starts waiting prewarms while the cap allows; render ones only once every compute one has started (a dispatch cannot
	 *  be skipped: one that comes before its pipeline makes it synchronously). Executor; a prewarm it starts that re-enters
	 *  returns at once. Nothing once the RHI's shutdown has released the device: earlier prewarms' callbacks still run then */
	void PumpPrewarms()
	{
		if (GPrewarmPumping || !GWebGPU.Device)
		{
			return;
		}
		GPrewarmPumping = true;
		const int32 RawCap = CVarPrewarmMaxInFlight.GetValueOnAnyThread();
		const int32 DomesticBatchSetting = CVarDomesticPrewarmBatchLimit.GetValueOnAnyThread();
		const int32 BatchLimit = (DomesticBatchSetting >= 0) ? DomesticBatchSetting : (GWebGPU.bDomesticSafeMode ? 8 : 0);
		const int32 Cap = (BatchLimit > 0 && (RawCap <= 0 || BatchLimit < RawCap)) ? BatchLimit : RawCap;
		int32 StartedThisTick = 0;
		bool bAllStarted = true;
		for (int32 Kind = 0; Kind < 2 && bAllStarted; ++Kind)
		{
			TArray<TUniqueFunction<void()>>& Backlog = GPrewarmBacklog[Kind];
			int32& Next = GPrewarmBacklogNext[Kind];
			while (Next < Backlog.Num() && (Cap <= 0 || GPrewarmInFlight.load() < Cap) && (BatchLimit <= 0 || StartedThisTick < BatchLimit))
			{
				TUniqueFunction<void()> Work = MoveTemp(Backlog[Next++]);
				++StartedThisTick;
				Work();
			}
			if (Next < Backlog.Num())
			{
				bAllStarted = false;
				GPrewarmHeld = true;
			}
			else
			{
				Backlog.Reset();
				Next = 0;
			}
		}
		if (bAllStarted && GPrewarmHeld)
		{
			GPrewarmHeld = false;
			UE_LOGF(LogWebGPU, Display, "WebGPU prewarm: the last waiting pipeline started at %.2f s (r.WebGPU.PrewarmMaxInFlight %d, at most %d in flight)",
				FPlatformTime::Seconds() - GStartTime, Cap, GPrewarmInFlightPeak.load());
		}
		GPrewarmPumping = false;
	}

	/** A recorded prewarm (executor): started now, or when a slot frees */
	void QueuePrewarm(int32 Kind, TUniqueFunction<void()>&& Work)
	{
		GPrewarmBacklog[Kind].Add(MoveTemp(Work));
		PumpPrewarms();
	}

	/** A prewarm pipeline went to the browser asynchronously (executor) */
	void PrewarmStarted()
	{
		const int32 Now = GPrewarmInFlight.fetch_add(1) + 1;
		GPrewarmInFlightPeak.store(FMath::Max(GPrewarmInFlightPeak.load(), Now));
	}

	/** Its callback ran (executor): the slot goes to the next waiting prewarm */
	void PrewarmCalledBack()
	{
		GPrewarmInFlight.fetch_sub(1);
		PumpPrewarms();
	}
}

namespace UE::WebGPU
{
	bool GPassMustDraw = false;   // WebGPUPipelines.h
	bool GPassKeptFrame = false;  // WebGPUPipelines.h
	int32 GKeptWorkDepth = 0;     // WebGPUPipelines.h

	void KeptWorkScopeHook(bool bBegin)
	{
		GWebGPUExecutor.Enqueue([bBegin]()
		{
			GKeptWorkDepth += bBegin ? 1 : -1;
			ensureMsgf(GKeptWorkDepth >= 0, TEXT("WebGPU: kept-work scope ended without a begin"));
			GKeptWorkDepth = FMath::Max(GKeptWorkDepth, 0);
		});
	}

	FCachedPipeline* FindOrCreateRenderPipeline(const FGraphicsPipelineStateInitializer& Init, FWebGPUShaderData* VS, FWebGPUShaderData* PS, const FStageGroup (&Groups)[2],
		WGPUIndexFormat StripIndexFormat)
	{
		FExecState& S = Exec();
		// -WebGPUPipelineRecord's "t": when this use came, before a synchronous creation below can take long
		const double UseSeconds = Recording() ? FPlatformTime::Seconds() - GStartTime : 0.0;
		// ("strip primitive topology but a strip index format of Undefined", 19 pipelines unusable
		// for their indexed draws): a strip pipeline drawn indexed names the index format, which is part of its key
		if (Init.PrimitiveType != PT_TriangleStrip)
		{
			StripIndexFormat = WGPUIndexFormat_Undefined;
		}
		// Pipeline key: the initializer's shaders and states, the pass formats and the layout signatures. States are
		// keyed by content, not by object: some callers create an equal state each frame (522 of a cold load's 608
		// pipelines came from one draw whose state objects changed every frame or two)
		const uint32 StateHashes[4] = {
			Init.BoundShaderState.VertexDeclarationRHI ? static_cast<FWebGPUVertexDeclaration*>(Init.BoundShaderState.VertexDeclarationRHI)->Hash : 0u,
			Init.BlendState ? static_cast<FWebGPUBlendState*>(Init.BlendState)->Hash : 0u,
			Init.RasterizerState ? static_cast<FWebGPURasterizerState*>(Init.RasterizerState)->Hash : 0u,
			Init.DepthStencilState ? static_cast<FWebGPUDepthStencilState*>(Init.DepthStencilState)->Hash : 0u };
		// The key inputs of the last draw by
		// content (the shaders' hashes, not their objects, whose addresses can be reused), and its key when they match
		struct FKeyInputs
		{
			FShaderHash Shaders[2];
			uint32 States[4];
			uint32 PrimitiveType, ColorCount, ColorFormats[8], DepthFormat, SampleCount, Signatures[2], StripIndexFormat;
		};
		FKeyInputs Inputs;
		FMemory::Memzero(Inputs);
		if (Init.BoundShaderState.VertexShaderRHI) { Inputs.Shaders[0] = Init.BoundShaderState.VertexShaderRHI->GetHash(); }
		if (Init.BoundShaderState.PixelShaderRHI) { Inputs.Shaders[1] = Init.BoundShaderState.PixelShaderRHI->GetHash(); }
		FMemory::Memcpy(Inputs.States, StateHashes, sizeof(StateHashes));
		Inputs.PrimitiveType = uint32(Init.PrimitiveType);
		Inputs.ColorCount = uint32(FMath::Min(S.ColorFormats.Num(), 8));
		for (uint32 Index = 0; Index < Inputs.ColorCount; ++Index) { Inputs.ColorFormats[Index] = uint32(S.ColorFormats[Index]); }
		Inputs.DepthFormat = uint32(S.DepthFormat);
		Inputs.SampleCount = uint32(S.SampleCount);
		Inputs.Signatures[0] = Groups[0].Signature;
		Inputs.Signatures[1] = Groups[1].Signature;
		Inputs.StripIndexFormat = uint32(StripIndexFormat);
		static FKeyInputs LastInputs;
		static uint32 LastKey = 0;
		static bool bLastValid = false;
		uint32 Key = 0;
		if (SubmitLevers().bPipelineKeyMemo && bLastValid && S.ColorFormats.Num() <= 8 && FMemory::Memcmp(&Inputs, &LastInputs, sizeof(Inputs)) == 0)
		{
			Key = LastKey;
		}
		else
		{
			// The shaders by content hash, not by RHI object, so a prewarmed pipeline is found by its draw
			const uint32 ShaderKeys[2] = { ShaderKeyOf(Init.BoundShaderState.VertexShaderRHI), ShaderKeyOf(Init.BoundShaderState.PixelShaderRHI) };
			Key = FCrc::MemCrc32(ShaderKeys, sizeof(ShaderKeys));
			Key = FCrc::MemCrc32(StateHashes, sizeof(StateHashes), Key);
			Key = FCrc::MemCrc32(&Init.PrimitiveType, sizeof(Init.PrimitiveType), Key);
			Key = FCrc::MemCrc32(S.ColorFormats.GetData(), S.ColorFormats.Num() * sizeof(WGPUTextureFormat), Key);
			Key = FCrc::MemCrc32(&S.DepthFormat, sizeof(S.DepthFormat), Key);
			Key = FCrc::MemCrc32(&S.SampleCount, sizeof(S.SampleCount), Key);
			Key = FCrc::MemCrc32(&Groups[0].Signature, sizeof(uint32), Key);
			Key = FCrc::MemCrc32(&Groups[1].Signature, sizeof(uint32), Key);
			if (StripIndexFormat != WGPUIndexFormat_Undefined)
			{
				Key = FCrc::MemCrc32(&StripIndexFormat, sizeof(StripIndexFormat), Key);   // other pipelines keep their keys (warm lists)
			}
			LastInputs = Inputs;
			LastKey = Key;
			bLastValid = true;
		}

		// WebGPU has no polygon fill mode (the descriptor below has no field for FillMode), so a wireframe fill on triangles is
		// filled instead. A triangle with no area draws nothing, so debug lines with a depth bias and no thickness, which are
		// batched as zero-area wireframe triangles (the skeleton's bones are drawn this way), do not show; lines with no depth
		// bias and no thickness are drawn as a line list, and lines with a thickness (with or without a depth bias) as solid
		// triangles, and both show.
		// Said once, at the first draw that asks for it, whoever made its pipeline (a prewarm is not a draw), at Display: a scope
		// fact, never a test failure. Point fill draws solid on D3D12 and Metal too, and fill mode does not change line and point
		// lists. Executor only; after the line, one test per draw
		static bool bLoggedWireframe = false;
		if (!bLoggedWireframe && Init.RasterizerState && static_cast<FWebGPURasterizerState*>(Init.RasterizerState)->Initializer.FillMode == FM_Wireframe
			&& !GInRenderPrewarm && Init.PrimitiveType != PT_LineList && Init.PrimitiveType != PT_PointList)
		{
			bLoggedWireframe = true;
			PrintConsoleLine(TEXT("WebGPU: a draw asks for a wireframe fill on triangles; WebGPU has no polygon fill mode, so its triangles are filled instead; a triangle with no area draws nothing (logged once)"));
		}

		FCachedPipeline* Cached = Pipelines().Find(Key);
		// A draw that writes depth or stencil is never skipped (r.WebGPU.SyncDepthWrites): its pipeline is made synchronously,
		// replacing an asynchronous one still compiling (a prewarm's; the callback releases its late result)
		const bool bDepthWriterNotReady = !GInRenderPrewarm && (!Cached || Cached->bPending) && WritesDepthOrStencil(Init, S.DepthFormat);
		const bool bSyncDepth = bDepthWriterNotReady && CVarSyncDepthWrites.GetValueOnAnyThread() != 0;
		const bool bSyncDepthReplaces = bSyncDepth && Cached;
		bool bReplacesPending = bSyncDepthReplaces;   // the synchronous creation below replaces an asynchronous one still compiling
		if (bSyncDepthReplaces)
		{
			if (Cached->bWanted)
			{
				Cached->bWanted = false;
				GWantedRenderPipelines.fetch_sub(1);
			}
			if (Cached->bPrewarm && !Cached->bDrawn)
			{
				++GPrewarmDrawn;   // a draw asked for it (still compiling), as counted below for entries that stay
				if (Cached->bUnboundPrewarm) { ++GPrewarmUnboundDrawn; }
			}
			Pipelines().Remove(Key);
			Cached = nullptr;
		}
		// A frame that is kept (an automation screenshot, a sky or reflection capture, a scene capture rendered once) must not
		// lose a draw to a pipeline still compiling: such draws make their pipeline synchronously, replacing a pending
		// asynchronous one (whose late result the callback releases)
		const bool bZeroBlackLiveDraw = !GInRenderPrewarm && (GWebGPU.bZeroBlackFrame || CVarZeroBlackFrame.GetValueOnAnyThread() != 0);
		const bool bMustDraw = (GPassMustDraw || GKeptWorkDepth > 0 || GIsAutomationTesting || bZeroBlackLiveDraw) && !GInRenderPrewarm;
		// -WebGPUPipelineRecord's "sync": on a player's machine with the defaults this use could not wait for the pipeline (it
		// writes depth or stencil, r.WebGPU.SyncDepthWrites 1, or a kept frame needs it: a sky or reflection capture, a scene
		// capture, Lumen's surface cache); not automation, a timed pass, -WebGPUSyncPipelines or this machine's cvars. Only
		// worked out while recording: no draw on a player's machine pays for it
		const bool bUseWaits = Recording() && !GInRenderPrewarm
			&& (GPassKeptFrame || GKeptWorkDepth > 0 || WritesDepthOrStencil(Init, S.DepthFormat));
		if (Cached && Cached->bPrewarm && !Cached->bDrawn && !GInRenderPrewarm)
		{
			Cached->bDrawn = true;   // a draw asked for a pipeline that a prewarm made (ready or still compiling)
			++GPrewarmDrawn;
			if (Cached->bUnboundPrewarm) { ++GPrewarmUnboundDrawn; }
		}
		if (Cached && Cached->bPending && bMustDraw)
		{
			if (Cached->bWanted)
			{
				Cached->bWanted = false;
				GWantedRenderPipelines.fetch_sub(1);
			}
			Pipelines().Remove(Key);
			Cached = nullptr;
			bReplacesPending = true;
		}
		if (!Cached)
		{
			FCachedPipeline NewPipeline;
			NewPipeline.bPrewarm = GInRenderPrewarm;
			NewPipeline.bUnboundPrewarm = GInRenderPrewarm && GInUnboundPrewarm;
			NewPipeline.Layouts[0] = Groups[0].Layout ? Groups[0].Layout : EmptyLayout();
			NewPipeline.Layouts[1] = Groups[1].Layout ? Groups[1].Layout : EmptyLayout();
			WGPUPipelineLayoutDescriptor LayoutDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
			LayoutDesc.bindGroupLayoutCount = 2;
			LayoutDesc.bindGroupLayouts = NewPipeline.Layouts;
			WGPUPipelineLayout PipelineLayout = wgpuDeviceCreatePipelineLayout(GWebGPU.Device, &LayoutDesc);

			// Vertex buffers from the declaration, only the attributes the shader reads
			FWebGPUVertexDeclaration* Declaration = static_cast<FWebGPUVertexDeclaration*>(Init.BoundShaderState.VertexDeclarationRHI);
			TArray<WGPUVertexBufferLayout, TInlineAllocator<MaxStreams>> Buffers;
			TArray<TArray<WGPUVertexAttribute, TInlineAllocator<8>>, TInlineAllocator<MaxStreams>> Attributes;
			Attributes.SetNum(MaxStreams + 1);
			TArray<uint32, TInlineAllocator<MaxStreams>> Strides; Strides.SetNumZeroed(MaxStreams);
			TArray<bool, TInlineAllocator<MaxStreams>> Instanced; Instanced.SetNumZeroed(MaxStreams);
			TSet<uint8> Provided;
			uint32 BgraColorMask = 0;
			if (Declaration)
			{
				for (const FVertexElement& Element : Declaration->Elements)
				{
					bool bUsed = false;
					for (const FWebGPUVertexInput& Input : VS->View.VertexInputs)
					{
						bUsed |= Input.Location == Element.AttributeIndex;
					}
					if (!bUsed || Element.StreamIndex >= MaxStreams)
					{
						continue;
					}
					if (!GWebGPU.bSupportsBgraVertexFormat && EVertexElementType(Element.Type) == VET_Color && Element.AttributeIndex < 32)
					{
						BgraColorMask |= (1u << uint32(Element.AttributeIndex));
					}
					WGPUVertexAttribute Attribute = WGPU_VERTEX_ATTRIBUTE_INIT;
					Attribute.format = WebGPUVertexFormat(EVertexElementType(Element.Type));
					Attribute.offset = Element.Offset;
					Attribute.shaderLocation = Element.AttributeIndex;
					Attributes[Element.StreamIndex].Add(Attribute);
					Strides[Element.StreamIndex] = Element.Stride;
					Instanced[Element.StreamIndex] = Element.bUseInstanceIndex != 0;
					Provided.Add(Element.AttributeIndex);
				}
			}
			for (int32 Stream = 0; Stream < MaxStreams; ++Stream)
			{
				WGPUVertexBufferLayout BufferLayout = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
				BufferLayout.arrayStride = Attributes[Stream].Num() ? Strides[Stream] : 0;
				BufferLayout.stepMode = Attributes[Stream].Num() ? (Instanced[Stream] ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex) : WGPUVertexStepMode_Undefined;
				BufferLayout.attributeCount = Attributes[Stream].Num();
				BufferLayout.attributes = Attributes[Stream].GetData();
				Buffers.Add(BufferLayout);
			}
			// Inputs with no element read a zero buffer (WebGPU requires every input), in the slot after the last stream
			int32 LastUsed = -1;
			for (int32 Stream = 0; Stream < MaxStreams; ++Stream)
			{
				if (Attributes[Stream].Num())
				{
					LastUsed = Stream;
					NewPipeline.UsedStreamMask |= 1u << Stream;
				}
			}
			for (const FWebGPUVertexInput& Input : VS->View.VertexInputs)
			{
				if (!Provided.Contains(Input.Location))
				{
					WGPUVertexAttribute Attribute = WGPU_VERTEX_ATTRIBUTE_INIT;
					Attribute.format = Input.ComponentType == 1 ? WGPUVertexFormat_Sint32x4 : (Input.ComponentType == 2 ? WGPUVertexFormat_Uint32x4 : WGPUVertexFormat_Float32x4);
					Attribute.offset = 0;
					Attribute.shaderLocation = Input.Location;
					Attributes[MaxStreams].Add(Attribute);
				}
			}
			int32 NumBuffers = LastUsed + 1;
			if (Attributes[MaxStreams].Num())
			{
				Buffers.SetNum(LastUsed + 1);
				WGPUVertexBufferLayout ZeroLayout = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
				ZeroLayout.arrayStride = 0;
				ZeroLayout.stepMode = WGPUVertexStepMode_Instance;
				ZeroLayout.attributeCount = Attributes[MaxStreams].Num();
				ZeroLayout.attributes = Attributes[MaxStreams].GetData();
				Buffers.Add(ZeroLayout);
				NumBuffers = Buffers.Num();
				NewPipeline.bNeedsZeroStream = true;
			}

			FWebGPURasterizerState* Raster = static_cast<FWebGPURasterizerState*>(Init.RasterizerState);
			FWebGPUDepthStencilState* Depth = static_cast<FWebGPUDepthStencilState*>(Init.DepthStencilState);
			FWebGPUBlendState* Blend = static_cast<FWebGPUBlendState*>(Init.BlendState);

			WGPURenderPipelineDescriptor Desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
			Desc.layout = PipelineLayout;
			// (A noperspective screen vertex shader with a perspective pixel shader on the mobile tier.)
			// Both tiers take the pixel shader's interpolation, as D3D linkage does; a text replacement
			// (linear dropped in every module) is not taken. A pair that already matches keeps the base module.
			Desc.vertex.module = VertexModuleMatching(VS, PS, BgraColorMask);
			Desc.vertex.entryPoint = WGPUStringView{ *VS->EntryPoint, size_t(VS->EntryPoint.Len()) };
			Desc.vertex.bufferCount = NumBuffers;
			Desc.vertex.buffers = Buffers.GetData();
			Desc.primitive.topology = Topology(Init.PrimitiveType);
			Desc.primitive.stripIndexFormat = StripIndexFormat;
			Desc.primitive.frontFace = WGPUFrontFace_CCW; // as D3D12 (FrontCounterClockwise): WebGPU's NDC has y up, no flip
			Desc.primitive.cullMode = WGPUCullMode_None;
			if (Raster)
			{
				Desc.primitive.cullMode = Raster->Initializer.CullMode == CM_CW ? WGPUCullMode_Back : (Raster->Initializer.CullMode == CM_CCW ? WGPUCullMode_Front : WGPUCullMode_None);
				Desc.primitive.unclippedDepth = GWebGPU.bDepthClipControl && Raster->Initializer.DepthClipMode == ERasterizerDepthClipMode::DepthClamp;
			}

			WGPUDepthStencilState DepthStencil = WGPU_DEPTH_STENCIL_STATE_INIT;
			if (S.DepthFormat != WGPUTextureFormat_Undefined)
			{
				DepthStencil.format = S.DepthFormat;
				if (Depth)
				{
					const FDepthStencilStateInitializerRHI& D = Depth->Initializer;
					DepthStencil.depthWriteEnabled = D.bEnableDepthWrite ? WGPUOptionalBool_True : WGPUOptionalBool_False;
					DepthStencil.depthCompare = WebGPUCompare(D.DepthTest);
					const bool bStencilFormat = S.DepthFormat == WGPUTextureFormat_Depth24PlusStencil8 || S.DepthFormat == WGPUTextureFormat_Depth32FloatStencil8;
					if (bStencilFormat && (D.bEnableFrontFaceStencil || D.bEnableBackFaceStencil))
					{
						DepthStencil.stencilFront = { WebGPUCompare(D.FrontFaceStencilTest), WebGPUStencilOp(D.FrontFaceStencilFailStencilOp), WebGPUStencilOp(D.FrontFaceDepthFailStencilOp), WebGPUStencilOp(D.FrontFacePassStencilOp) };
						if (D.bEnableBackFaceStencil)
						{
							DepthStencil.stencilBack = { WebGPUCompare(D.BackFaceStencilTest), WebGPUStencilOp(D.BackFaceStencilFailStencilOp), WebGPUStencilOp(D.BackFaceDepthFailStencilOp), WebGPUStencilOp(D.BackFacePassStencilOp) };
						}
						else
						{
							DepthStencil.stencilBack = DepthStencil.stencilFront;
						}
						DepthStencil.stencilReadMask = D.StencilReadMask;
						DepthStencil.stencilWriteMask = D.StencilWriteMask;
					}
				}
				else
				{
					DepthStencil.depthWriteEnabled = WGPUOptionalBool_False;
					DepthStencil.depthCompare = WGPUCompareFunction_Always;
				}
				if (Raster)
				{
					DepthStencil.depthBias = int32(Raster->Initializer.DepthBias * float(1 << 24));
					DepthStencil.depthBiasSlopeScale = Raster->Initializer.SlopeScaleDepthBias;
				}
				Desc.depthStencil = &DepthStencil;
			}
			Desc.multisample.count = S.SampleCount;

			TArray<WGPUColorTargetState, TInlineAllocator<8>> Targets;
			TArray<WGPUBlendState, TInlineAllocator<8>> BlendStates;
			BlendStates.SetNum(S.ColorFormats.Num());
			for (int32 Index = 0; Index < S.ColorFormats.Num(); ++Index)
			{
				WGPUColorTargetState Target = WGPU_COLOR_TARGET_STATE_INIT;
				Target.format = S.ColorFormats[Index];
				Target.writeMask = WGPUColorWriteMask_All;
				if (Blend)
				{
					const FBlendStateInitializerRHI& B = Blend->Initializer;
					const FBlendStateInitializerRHI::FRenderTarget& RT = B.RenderTargets[B.bUseIndependentRenderTargetBlendStates ? Index : 0];
					Target.writeMask = WGPUColorWriteMask((RT.ColorWriteMask & CW_RED ? WGPUColorWriteMask_Red : 0) | (RT.ColorWriteMask & CW_GREEN ? WGPUColorWriteMask_Green : 0)
						| (RT.ColorWriteMask & CW_BLUE ? WGPUColorWriteMask_Blue : 0) | (RT.ColorWriteMask & CW_ALPHA ? WGPUColorWriteMask_Alpha : 0));
					const bool bOpaque = RT.ColorBlendOp == BO_Add && RT.ColorSrcBlend == BF_One && RT.ColorDestBlend == BF_Zero
						&& RT.AlphaBlendOp == BO_Add && RT.AlphaSrcBlend == BF_One && RT.AlphaDestBlend == BF_Zero;
					if (!bOpaque)
					{
						WGPUBlendState& State = BlendStates[Index];
						State.color = { WebGPUBlendOp(RT.ColorBlendOp), WebGPUBlendFactor(RT.ColorSrcBlend), WebGPUBlendFactor(RT.ColorDestBlend) };
						State.alpha = { WebGPUBlendOp(RT.AlphaBlendOp), WebGPUBlendFactor(RT.AlphaSrcBlend), WebGPUBlendFactor(RT.AlphaDestBlend) };
						// WebGPU requires factors One for min/max
						if (RT.ColorBlendOp == BO_Min || RT.ColorBlendOp == BO_Max) { State.color.srcFactor = State.color.dstFactor = WGPUBlendFactor_One; }
						if (RT.AlphaBlendOp == BO_Min || RT.AlphaBlendOp == BO_Max) { State.alpha.srcFactor = State.alpha.dstFactor = WGPUBlendFactor_One; }
						Target.blend = &State;
					}
				}
				// A target the pixel shader writes no output for must not be written (ShaderFormatWGSL records the outputs)
				if (PS && PS->View.Header && PS->View.Header->Pad[2] == 1 && !(PS->View.Header->Pad[1] & (1u << Index)))
				{
					Target.writeMask = WGPUColorWriteMask_None;
					Target.blend = nullptr;
				}
				Targets.Add(Target);
			}
			WGPUFragmentState Fragment = WGPU_FRAGMENT_STATE_INIT;
			if (PS && PS->ModuleNow())
			{
				// the variant for the bound storage formats, as compute pipelines take it: a pixel shader's
				// storage texture declared with DXC's guess (r32uint, r32float) against an R8Uint or R8Unorm one failed the pipeline
				// ("The layout's binding format ... doesn't match the shader's binding format")
				Fragment.module = ModuleFor(PS, Groups[1]);
				Fragment.entryPoint = WGPUStringView{ *PS->EntryPoint, size_t(PS->EntryPoint.Len()) };
				Fragment.targetCount = Targets.Num();
				Fragment.targets = Targets.GetData();
				Desc.fragment = &Fragment;
			}
			else if (Targets.Num() > 0 || GWebGPU.bFragmentStageAlways)
			{
				// A depth-only draw inside a pass with color targets (UE's mobile depth prepass in the base pass): WebGPU wants the
				// pipeline's targets to match the pass, so an empty fragment stage that writes none of them. Also with no targets on
				// WebKit, where a render bundle drawing with no fragment stage breaks the passes after it (GWebGPU.bFragmentStageAlways)
				static WGPUShaderModule NullFragment = nullptr;
				if (!NullFragment)
				{
					const char* Code = "@fragment fn main() {}";
					WGPUShaderSourceWGSL Source = WGPU_SHADER_SOURCE_WGSL_INIT;
					Source.code = WGPUStringView{ Code, strlen(Code) };
					WGPUShaderModuleDescriptor ModuleDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
					ModuleDesc.nextInChain = &Source.chain;
					NullFragment = wgpuDeviceCreateShaderModule(GWebGPU.Device, &ModuleDesc);
				}
				for (WGPUColorTargetState& Target : Targets)
				{
					Target.writeMask = WGPUColorWriteMask_None;
					Target.blend = nullptr;
				}
				Fragment.module = NullFragment;
				Fragment.entryPoint = WGPUStringView{ "main", 4 };
				Fragment.targetCount = Targets.Num();
				Fragment.targets = Targets.GetData();
				Desc.fragment = &Fragment;
			}
			static const bool bSyncPipelines = FParse::Param(FCommandLine::Get(), TEXT("WebGPUSyncPipelines"));
			if (!bSyncPipelines && !bMustDraw && !bSyncDepth && CVarAsyncPipelines.GetValueOnAnyThread() != 0)
			{
				// The callback runs on the executor: Wasm, the main thread's event loop between drains; native, the
				// executor's ProcessEvents while an async operation is outstanding
				NewPipeline.bPending = true;
				++GPendingPipelines;
				const bool bPrewarmSlot = GInRenderPrewarm;   // r.WebGPU.PrewarmMaxInFlight
				if (bPrewarmSlot)
				{
					PrewarmStarted();
				}
				{
					FPipelineStats& Stats = PipelineStats();
					const double NowS = FPlatformTime::Seconds();
					Stats.StartS.Add(Key, NowS);
					TimeRequest(Key, "render", VS->EntryPoint, PS ? PS->EntryPoint : FAnsiString());
					if (Stats.BatchFirstS < 0.0) { Stats.BatchFirstS = NowS; }
				}
				GWebGPUExecutor.BeginAsync();
				WGPUCreateRenderPipelineAsyncCallbackInfo Callback = WGPU_CREATE_RENDER_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
				Callback.mode = UE::WebGPU::WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
				Callback.userdata1 = reinterpret_cast<void*>(uintptr_t(Key));
				Callback.userdata2 = bPrewarmSlot ? reinterpret_cast<void*>(uintptr_t(1)) : nullptr;
				Callback.callback = [](WGPUCreatePipelineAsyncStatus Status, WGPURenderPipeline Pipeline, WGPUStringView Message, void* User1, void* User2)
				{
					// Last, once this callback has filled the cache entry: the pending count, which the game reads as settled
					// (WebGPUPendingRenderPipelines), then a prewarm's slot, which goes to the next waiting prewarm
					ON_SCOPE_EXIT { --GPendingPipelines; if (User2) { PrewarmCalledBack(); } };
					GWebGPUExecutor.EndAsync();
					{
						FPipelineStats& Stats = PipelineStats();
						const double NowS = FPlatformTime::Seconds();
						double StartedS = NowS;
						Stats.StartS.RemoveAndCopyValue(uint32(uintptr_t(User1)), StartedS);
						TimeCallback(uint32(uintptr_t(User1)), Status == WGPUCreatePipelineAsyncStatus_Success);
						const double Ms = (NowS - StartedS) * 1000.0;
						if (Recording())
						{
							// Each pipeline's request-to-callback time, so a prewarm can start the slowest first
							FString Line = FString::Printf(TEXT("{\"compiled\":%u,\"ms\":%.1f}"), uint32(uintptr_t(User1)), Ms);
							FScopeLock Lock(&PipelineRecord().Lock);
							PipelineRecord().Lines.Add(MoveTemp(Line));
						}
						++Stats.BatchDone;
						Stats.BatchSumMs += Ms;
						Stats.BatchMaxMs = FMath::Max(Stats.BatchMaxMs, Ms);
						if (GPendingPipelines == 1)   // this one was the last compiling (counted until the callback returns)
						{
							UE_LOGF(LogWebGPU, Display, "WebGPU pipelines: %d created; async batch of %d drained in %.0f ms (request to callback: mean %.1f ms, max %.1f ms)",
								Stats.Created, Stats.BatchDone, (NowS - Stats.BatchFirstS) * 1000.0, Stats.BatchSumMs / FMath::Max(1, Stats.BatchDone), Stats.BatchMaxMs);
							Stats.BatchDone = 0; Stats.BatchFirstS = -1.0; Stats.BatchSumMs = 0.0; Stats.BatchMaxMs = 0.0;
						}
					}
					FCachedPipeline* Entry = Pipelines().Find(uint32(uintptr_t(User1)));
					if (Status != WGPUCreatePipelineAsyncStatus_Success)
					{
						UE_LOGF(LogWebGPU, Warning, "async render pipeline %08x failed: %.*hs", uint32(uintptr_t(User1)), int32(Message.length), Message.data);
					}
					if (Entry && Entry->bPending && Entry->bWanted)
					{
						Entry->bWanted = false;
						GWantedRenderPipelines.fetch_sub(1);
					}
					if (Entry && Entry->bPending && Status == WGPUCreatePipelineAsyncStatus_Success)
					{
						Entry->Render = Pipeline;
						Entry->bPending = false;
						return;
					}
					if (Entry && Entry->bPending && Entry->bPrewarm)
					{
						// A prewarmed pipeline that failed (a list from another build, a storage format
						// the record lacks) leaves the cache, so the draw that needs it builds its own with its real bindings
						Pipelines().Remove(uint32(uintptr_t(User1)));
						Entry = nullptr;
					}
					if (Entry && Entry->bPending)
					{
						// A validation failure is marked and reported (the page's hook included) as a synchronous one is
						if (Status == WGPUCreatePipelineAsyncStatus_ValidationError)
						{
							MarkFailed(uint32(uintptr_t(User1)), EPipelineKind::Render, TEXT("async"), Message);
						}
						Entry->bPending = false;   // failed: its draws stay skipped, as a failed sync pipeline's would fail
					}
					if (Pipeline)
					{
						wgpuRenderPipelineRelease(Pipeline);   // the cache entry is gone or already filled
					}
				};
				wgpuDeviceCreateRenderPipelineAsync(GWebGPU.Device, &Desc, Callback);
			}
			else
			{
				// A pipeline Dawn rejects names its shaders in the error line
				auto ShaderName = [](FWebGPUShaderData* Shader) -> FString
				{
					if (!Shader) { return TEXT("none"); }
					return Shader->RHIShader ? FString::Printf(TEXT("%s %s"), Shader->RHIShader->GetShaderName(), *Shader->RHIShader->GetHash().ToString().Left(16))
						: FString(ANSI_TO_TCHAR(*Shader->EntryPoint));
				};
				const FString Context = FString::Printf(TEXT("render pipeline: VS %s, PS %s]"), *ShaderName(VS), *ShaderName(PS));
				GWebGPUErrorContext = *Context;
				// Its timing lines (at a draw only, not for a prewarm made synchronously): every condition that made it synchronous
				FSyncCreation Sync;
				if (!GInRenderPrewarm)
				{
					Sync.Name = FString(TEXT("render ")) + ANSI_TO_TCHAR(*VS->EntryPoint) + (PS ? FString(TEXT("/")) + ANSI_TO_TCHAR(*PS->EntryPoint) : FString());
					auto AddWhy = [&Sync](const TCHAR* Text) { Sync.Why += Sync.Why.IsEmpty() ? Text : *(FString(TEXT(", ")) + Text); };
					if (bSyncPipelines || CVarAsyncPipelines.GetValueOnAnyThread() == 0) { AddWhy(TEXT("asynchronous pipelines are off")); }
					if ((GPassMustDraw && GPassKeptFrame) || GKeptWorkDepth > 0) { AddWhy(TEXT("a kept frame needs it")); }
					if (GPassMustDraw && !GPassKeptFrame) { AddWhy(TEXT("a timed pass needs it")); }
					if (GIsAutomationTesting) { AddWhy(TEXT("automation")); }
					if (bSyncDepth) { AddWhy(TEXT("it writes depth or stencil")); }
					if (bReplacesPending) { AddWhy(TEXT("replacing an asynchronous creation still compiling")); }
					BeginSyncCreation(Sync, Key);
				}
				const double SyncStartS = FPlatformTime::Seconds();
				TestArmPipelineInternalError(TEXT("render"));
				// In its error scopes (validation, internal, out of memory): a pipeline that fails is marked, released and its draws are
				// skipped (MarkFailed)
				PushCreationScopes();
				NewPipeline.Render = wgpuDeviceCreateRenderPipeline(GWebGPU.Device, &Desc);
				if (Sync.bTimed)
				{
					Sync.CallMs = (FPlatformTime::Seconds() - Sync.StartS) * 1000.0;
				}
				PopCreationScope(Key, EPipelineKind::Render, FString::Printf(TEXT("VS %s, PS %s"), *ShaderName(VS), *ShaderName(PS)), MoveTemp(Sync));
				GWebGPUErrorContext = nullptr;
				if (bSyncDepth && !bMustDraw && !bSyncPipelines && CVarAsyncPipelines.GetValueOnAnyThread() != 0)
				{
					// One line per pipeline made synchronously only because it writes depth or stencil: each may cost the frame a
					// compile that the async path or the pipeline prewarm would have hidden (the browser can defer the work to the
					// next submit, so the time here can be small)
					++GSyncDepthPipelines;
					UE_LOGF(LogWebGPU, Display, "WebGPU depth-writing pipeline %08x made at its draw (%hs/%hs, %hs): %.1f ms; %d so far", Key, *VS->EntryPoint,
						PS ? *PS->EntryPoint : "-", bSyncDepthReplaces ? "was compiling" : "new", (FPlatformTime::Seconds() - SyncStartS) * 1000.0, GSyncDepthPipelines);
				}
			}
			wgpuPipelineLayoutRelease(PipelineLayout);
			Cached = &Pipelines().Add(Key, NewPipeline);
			if (Recording())
			{
				Cached->bSyncRecorded = bUseWaits;
				Cached->RecordedBackBufferTargets = S.BackBufferTargets;
				FString Line = RecordLine(Key, Init, Groups, bUseWaits, UseSeconds);
				FScopeLock Lock(&PipelineRecord().Lock);
				PipelineRecord().Lines.Add(MoveTemp(Line));
			}
			if (!GInRenderPrewarm)
			{
				++GDrawCreated;
			}
			if (++PipelineStats().Created % 50 == 0 && !Cached->bPending)
			{
				UE_LOGF(LogWebGPU, Display, "WebGPU pipelines: %d created (synchronously)", PipelineStats().Created);
			}
			static const bool bPipelineLog = FParse::Param(FCommandLine::Get(), TEXT("WebGPUPipelineLog"));
			if (bPipelineLog)
			{
				// One line per new pipeline: the shaders (hash prefixes), both layout signatures, the pass formats and the
				// state objects, then the distinct counts of each, so a burst of pipelines can be traced to what varies
				FPipelineStats& Stats = PipelineStats();
				auto HashOf = [](FWebGPUShaderData* Shader) -> uint32
				{
					if (!Shader || !Shader->RHIShader) { return 0u; }
					const auto Hash = Shader->RHIShader->GetHash();   // FSHAHash or a 64-bit hash, depending on the RHI build
					return FCrc::MemCrc32(&Hash, sizeof(Hash));
				};
				const uint32 VSHash = HashOf(VS), PSHash = HashOf(PS);
				const uint32 Formats = FCrc::MemCrc32(S.ColorFormats.GetData(), S.ColorFormats.Num() * sizeof(WGPUTextureFormat),
					FCrc::MemCrc32(&S.DepthFormat, sizeof(S.DepthFormat), S.SampleCount));
				uint32 StateKey = FCrc::MemCrc32(StateHashes, sizeof(StateHashes));
				StateKey = FCrc::MemCrc32(&Init.PrimitiveType, sizeof(Init.PrimitiveType), StateKey);
				Stats.ShaderPairs.Add((uint64(VSHash) << 32) | PSHash);
				Stats.SignaturePairs.Add((uint64(Groups[0].Signature) << 32) | Groups[1].Signature);
				Stats.PassFormats.Add(Formats);
				Stats.States.Add(StateKey);
				UE_LOGF(LogWebGPU, Display, "WebGPU pipeline %d at %.2f s: VS %08x PS %08x sig %08x/%08x formats %08x (%d colour, first %d, depth %d, x%u) state %08x; distinct: %d shader pairs, %d signature pairs, %d pass formats, %d states",
					Stats.Created, FPlatformTime::Seconds() - GStartTime, VSHash, PSHash, Groups[0].Signature, Groups[1].Signature, Formats,
					S.ColorFormats.Num(), S.ColorFormats.Num() ? int32(S.ColorFormats[0]) : -1, int32(S.DepthFormat), S.SampleCount, StateKey,
					Stats.ShaderPairs.Num(), Stats.SignaturePairs.Num(), Stats.PassFormats.Num(), Stats.States.Num());
			}
		}
		if (Recording() && bUseWaits && !Cached->bSyncRecorded)
		{
			// A pipeline a skippable draw made, used now by a draw that cannot wait for it: on a player's machine, where the
			// prewarm may still be compiling it, this use makes it synchronously, so it is recorded once more with "sync"
			Cached->bSyncRecorded = true;
			Cached->RecordedBackBufferTargets |= S.BackBufferTargets;
			FString Line = RecordLine(Key, Init, Groups, true, UseSeconds);
			FScopeLock Lock(&PipelineRecord().Lock);
			PipelineRecord().Lines.Add(MoveTemp(Line));
		}
		if (Recording() && !GInRenderPrewarm && (S.BackBufferTargets & ~Cached->RecordedBackBufferTargets) != 0)
		{
			// A pipeline made for an off-screen target, used now on the back buffer (its key does not say which target is the
			// back buffer): recorded once more with "bb", so a replay on another canvas format prewarms this use too
			Cached->RecordedBackBufferTargets |= S.BackBufferTargets;
			FString Line = RecordLine(Key, Init, Groups, Cached->bSyncRecorded, UseSeconds);
			FScopeLock Lock(&PipelineRecord().Lock);
			PipelineRecord().Lines.Add(MoveTemp(Line));
		}
		if (bDepthWriterNotReady && Cached->bPending)
		{
			// r.WebGPU.SyncDepthWrites 0: the caller skips this depth- or stencil-writing draw (logged at powers of two)
			++GSkippedDepthDraws;
			if (FMath::IsPowerOfTwo(GSkippedDepthDraws))
			{
				UE_LOGF(LogWebGPU, Display, "WebGPU depth-writing draws skipped while their pipeline compiled: %d (latest %08x)", GSkippedDepthDraws, Key);
			}
		}
		return Cached;
	}

	FCachedPipeline* FindOrCreateComputePipeline(FWebGPUShaderData* CS, const FStageGroup& Group)
	{
		// -WebGPUPipelineRecord's "t": when this dispatch came, before the synchronous creation below can take long
		const double UseSeconds = Recording() ? FPlatformTime::Seconds() - GStartTime : 0.0;
		// By the shader's content hash, as render pipelines; a module address can be reused after a GC
		const uint32 Key = ComputeKey(CS, Group);
		FCachedPipeline* Cached = Pipelines().Find(Key);
		if (Cached && Cached->bFailed && !Cached->Compute)
		{
			ReportHeldFailure(Key, *Cached);   // a prewarm's failure: reported at the first dispatch that needs it
			return Cached;
		}
		FString OverLimit;
		if ((!Cached || (!Cached->Compute && !Cached->bFailed)) && ExceedsWorkgroupSizeLimits(CS, OverLimit))
		{
			// Not created: binding a pipeline over the limits would invalidate this submit's command buffer before its error
			// scope could mark it. A recorded list still gets the line (another device may have the limits for it)
			if (!Cached && Recording())
			{
				FString Line = RecordComputeLine(Key, CS, Group, UseSeconds);
				FScopeLock Lock(&PipelineRecord().Lock);
				PipelineRecord().Lines.Add(MoveTemp(Line));
			}
			return MarkOverWorkgroupLimits(Key, CS, Group, OverLimit);
		}
		if (Cached && Cached->bPending && !Cached->Compute)
		{
			// A prewarm still compiling: a dispatch cannot be skipped, so the pipeline is made now (the async result is dropped)
			WGPUPipelineLayout PipelineLayout = nullptr;
			const WGPUComputePipelineDescriptor Desc = ComputeDesc(CS, Group, Cached->Layouts, PipelineLayout);
			Cached->Compute = CreateComputeChecked(Key, CS, Desc, TEXT("its prewarm was still compiling"));
			wgpuPipelineLayoutRelease(PipelineLayout);
			++GComputeLate;
			static int32 Logged = 0;
			if (Logged++ < 8)
			{
				UE_LOGF(LogWebGPU, Display, "WebGPU compute prewarm late: CS %hs dispatched before its pipeline compiled (made synchronously)", *CS->EntryPoint);
			}
		}
		if (!Cached)
		{
			FCachedPipeline NewPipeline;
			NewPipeline.Layouts[0] = Group.Layout ? Group.Layout : EmptyLayout();
			WGPUPipelineLayout PipelineLayout = nullptr;
			const WGPUComputePipelineDescriptor Desc = ComputeDesc(CS, Group, NewPipeline.Layouts, PipelineLayout);
			NewPipeline.Compute = CreateComputeChecked(Key, CS, Desc, TEXT("no finished prewarm: not listed, or its prewarm hasn't run yet"));
			wgpuPipelineLayoutRelease(PipelineLayout);
			Cached = &Pipelines().Add(Key, NewPipeline);
			if (Recording())
			{
				FString Line = RecordComputeLine(Key, CS, Group, UseSeconds);
				FScopeLock Lock(&PipelineRecord().Lock);
				PipelineRecord().Lines.Add(MoveTemp(Line));
			}
		}
		return Cached;
	}
}

// The prewarm and record entry points the game's Wasm driver calls
// (a game's own prewarm list)
void WebGPUPrewarmRenderPipeline(const FWebGPUPrewarmDesc& Desc)
{
	++GPrewarmQueued;
	++GPrewarmsWaiting;
	if (Desc.bUnboundLayouts) { ++GPrewarmUnboundQueued; }
	// The executor owns the pipeline cache and the pass state: the prewarm runs there with the recorded pass formats and no
	// bindings, and keeps the shaders and state objects alive until it ran
	auto Work = [Desc,
		VS = TRefCountPtr<FRHIVertexShader>(Desc.Init.BoundShaderState.VertexShaderRHI),
		PS = TRefCountPtr<FRHIPixelShader>(Desc.Init.BoundShaderState.PixelShaderRHI),
		Decl = TRefCountPtr<FRHIVertexDeclaration>(Desc.Init.BoundShaderState.VertexDeclarationRHI),
		Blend = TRefCountPtr<FRHIBlendState>(Desc.Init.BlendState),
		Raster = TRefCountPtr<FRHIRasterizerState>(Desc.Init.RasterizerState),
		Depth = TRefCountPtr<FRHIDepthStencilState>(Desc.Init.DepthStencilState)]() mutable
	{
		// Waiting until it returns, by when its counts are in and an async creation is in r.WebGPU.PendingPipelines
		ON_SCOPE_EXIT { --GPrewarmsWaiting; };
		// The references go back to the render side once the prewarm ran, as the executor's other ones do (DeferRelease)
		ON_SCOPE_EXIT { DeferRelease(VS); DeferRelease(PS); DeferRelease(Decl); DeferRelease(Blend); DeferRelease(Raster); DeferRelease(Depth); };
		// Every reason the recorded layouts of both stages are stale on this device, found before any other skip so a line
		// counts once for its dynamic offsets whatever else skips it (a PSO cache entry's unbound layouts are this device's own)
		const uint32 Stale = Desc.bUnboundLayouts ? uint32(StaleLayoutNone) : StaleRecordedLayout(Desc.LayoutWords[0]) | StaleRecordedLayout(Desc.LayoutWords[1]);
		if (Stale & StaleLayoutDynamicOffsets)
		{
			++GPrewarmOtherDynamicOffsets;
		}
		FExecState& S = Exec();
		FWebGPUShaderData* VSData = WebGPUGetShaderData(VS.GetReference());
		FWebGPUShaderData* PSData = WebGPUGetShaderData(PS.GetReference());
		if (!VSData || !VSData->ModuleNow())
		{
			++GPrewarmSkipped;
			++GPrewarmNoModule;
			return;
		}
		// The layouts as BuildStageGroup makes them with nothing bound; a draw that binds depth or storage textures has a
		// different signature, so its prewarm is skipped (counted) rather than built with a wrong layout. Nothing bound includes
		// the static uniform buffers: a prewarm that waited for a slot starts mid-frame, where the last pass's are still set.
		// About twenty pass uniform buffers share the SceneTextures slot, so the one there can be another pass's, whose resource
		// at this shader's index is of another type (a storage texture binding called through such a resource as a texture)
		BumpBindings();   // stage skip
		FStageBindings Saved[2] = { MoveTemp(S.Stages[0]), MoveTemp(S.Stages[1]) };
		TArray<TRefCountPtr<FRHIUniformBuffer>> SavedStatic = MoveTemp(S.StaticUniformBuffers);
		S.Stages[0] = FStageBindings();
		S.Stages[1] = FStageBindings();
		FStageGroup Groups[2];
		// Signatures only; a layout is made below for the stage group that is used (an unbound one can hold a storage
		// texture without a format, which the browser rejects: three pageerrors a load from the SM5 list's lines of one pixel
		// shader, whose storage bindings 4-6 are r32uint and r8uint when bound)
		TArray<WGPUBindGroupLayoutEntry> UnboundEntries[2];
		BuildStageGroup(VSData, 0, WGPUShaderStage_Vertex, Groups[0], &UnboundEntries[0]);
		BuildStageGroup(PSData, 1, WGPUShaderStage_Fragment, Groups[1], &UnboundEntries[1]);
		S.Stages[0] = MoveTemp(Saved[0]);
		S.Stages[1] = MoveTemp(Saved[1]);
		S.StaticUniformBuffers = MoveTemp(SavedStatic);
		if (Groups[0].bOverLimit || Groups[1].bOverLimit)
		{
			++GPrewarmSkipped;   // over the device's storage buffer limit: its draws are skipped too
			return;
		}
		// The layouts made here are labelled with their shader's entry point, as BuildStageGroup's are
		auto StageEntryPoint = [&](int32 Stage) { const FWebGPUShaderData* Data = Stage ? PSData : VSData; return Data ? FAnsiStringView(Data->EntryPoint) : FAnsiStringView(); };
		// An entry with unbound layouts (a PSO cache entry): each stage's layout is the one its shader gives with nothing bound.
		// A storage texture's format comes only from what is bound (the unbound layout has none, which the browser rejects), so
		// a stage with one skips the entry
		if (Desc.bUnboundLayouts)
		{
			for (const FWebGPUShaderData* Data : { VSData, PSData })
			{
				const TConstArrayView<FWebGPUShaderBinding> Bindings = Data ? Data->View.Bindings : TConstArrayView<FWebGPUShaderBinding>();
				for (const FWebGPUShaderBinding& Binding : Bindings)
				{
					if (Binding.Kind == EWebGPUBindingKind::StorageTexture)
					{
						++GPrewarmSkipped;
						++GPrewarmUnboundStorage;
						return;
					}
				}
			}
		}
		for (int32 Stage = 0; Stage < 2 && Desc.bUnboundLayouts; ++Stage)
		{
			if (!Groups[Stage].Layout)
			{
				Groups[Stage].Layout = LayoutFromEntries(Groups[Stage].Signature, UnboundEntries[Stage], StageEntryPoint(Stage));
			}
		}
		if (Stale != StaleLayoutNone)
		{
			++GPrewarmSkipped;
			return;
		}
		// A stage whose unbound layout differs: the recorded layout, registered under its signature for the later draw
		for (int32 Stage = 0; Stage < 2 && !Desc.bUnboundLayouts; ++Stage)
		{
			if (Groups[Stage].Signature != Desc.Signatures[Stage] && (Desc.LayoutWords[Stage].Num() || Desc.Signatures[Stage] == 0))
			{
				const TArray<WGPUBindGroupLayoutEntry> Entries = LayoutFromWords(Desc.LayoutWords[Stage]);
				Groups[Stage].Layout = LayoutFromEntries(Desc.Signatures[Stage], Entries, StageEntryPoint(Stage));
				Groups[Stage].Signature = Desc.Signatures[Stage];
				++GPrewarmRebuiltLayouts;
			}
			else if (!Groups[Stage].Layout && Groups[Stage].Signature == Desc.Signatures[Stage])
			{
				Groups[Stage].Layout = LayoutFromEntries(Groups[Stage].Signature, UnboundEntries[Stage], StageEntryPoint(Stage));   // the unbound layout is the one recorded
			}
		}
		if (!Desc.bUnboundLayouts && (Groups[0].Signature != Desc.Signatures[0] || Groups[1].Signature != Desc.Signatures[1]))
		{
			++GPrewarmSkipped;
			const bool bVertex = Groups[0].Signature != Desc.Signatures[0];
			const bool bPixel = Groups[1].Signature != Desc.Signatures[1];
			if (bVertex) { ++GPrewarmVertexMismatch; }
			if (bPixel) { ++GPrewarmPixelMismatch; }
			// The first few, with the shaders' entry points: which stage's bound resources change the layout
			static int32 Logged = 0;
			if (Logged++ < 12)
			{
				UE_LOGF(LogWebGPU, Display, "WebGPU prewarm skipped: layout signature %08x/%08x unbound, %08x/%08x recorded (VS %hs, PS %hs)",
					Groups[0].Signature, Groups[1].Signature, Desc.Signatures[0], Desc.Signatures[1], *VSData->EntryPoint, PSData ? *PSData->EntryPoint : "-");
			}
			return;
		}
		const TArray<WGPUTextureFormat, TInlineAllocator<8>> SavedColors = S.ColorFormats;
		const WGPUTextureFormat SavedDepth = S.DepthFormat;
		const uint32 SavedSamples = S.SampleCount;
		const uint32 SavedBackBufferTargets = S.BackBufferTargets;
		S.BackBufferTargets = 0;
		S.ColorFormats.Reset();
		for (uint32 Format : Desc.ColorFormats) { S.ColorFormats.Add(WGPUTextureFormat(Format)); }
		S.DepthFormat = WGPUTextureFormat(Desc.DepthFormat);
		S.SampleCount = Desc.SampleCount;
		// The recorded storage formats pick the module variants, as the draw's bindings will
		for (int32 Stage = 0; Stage < 2; ++Stage)
		{
			for (const TPair<uint32, uint32>& Pair : Desc.StorageFormats[Stage])
			{
				Groups[Stage].StorageFormats.Add({ Pair.Key, GWebGPU.bTier1Formats ? WGPUTextureFormat(Pair.Value) : WebGPUCoreStorageFormat(WGPUTextureFormat(Pair.Value)) });
			}
		}
		const int32 Before = PipelineStats().Created;
		GInRenderPrewarm = true;
		GInUnboundPrewarm = Desc.bUnboundLayouts;
		FCachedPipeline* Made = FindOrCreateRenderPipeline(Desc.Init, VSData, PSData, Groups);
		GInRenderPrewarm = false;
		GInUnboundPrewarm = false;
		if (PipelineStats().Created != Before)
		{
			++GPrewarmCreated;
			if (Desc.bUnboundLayouts) { ++GPrewarmUnboundCreated; }
		}
		if (Made && Made->bPrewarm && !Made->bPending && !Made->Render)
		{
			// a synchronous creation that failed: not kept under the draw's key either
			for (auto It = Pipelines().CreateIterator(); It; ++It)
			{
				if (&It.Value() == Made)
				{
					It.RemoveCurrent();
					break;
				}
			}
		}
		S.ColorFormats = SavedColors;
		S.BackBufferTargets = SavedBackBufferTargets;
		S.DepthFormat = SavedDepth;
		S.SampleCount = SavedSamples;
	};
	// r.WebGPU.PrewarmMaxInFlight: it starts now, or when a slot frees and no compute prewarm is waiting
	GWebGPUExecutor.Enqueue([Work = MoveTemp(Work)]() mutable { QueuePrewarm(1, MoveTemp(Work)); });
}

void WebGPUPrewarmComputePipeline(const FWebGPUComputePrewarmDesc& Desc)
{
	++GComputeQueued;
	++GPrewarmsWaiting;
	ComputeInFlight(1);
	auto Work = [Desc = Desc]() mutable   // a copy that is not const, for the release below
	{
		ON_SCOPE_EXIT { --GPrewarmsWaiting; };   // waiting until it returns, as a render prewarm
		ON_SCOPE_EXIT { DeferRelease(Desc.Shader); };   // to the render side once the prewarm ran
		FWebGPUShaderData* CS = WebGPUGetShaderData(Desc.Shader.GetReference());
		// Every reason the recorded layout is stale on this device (a line counts once for its dynamic offsets whatever else
		// skips it)
		const uint32 Stale = StaleRecordedLayout(Desc.LayoutWords);
		if (Stale & StaleLayoutDynamicOffsets)
		{
			++GPrewarmOtherDynamicOffsets;
		}
		if (!CS || !CS->HasCode() || Stale != StaleLayoutNone)
		{
			++GComputeSkipped;
			ComputeInFlight(-1);
			return;
		}
		// The group as the dispatch builds it: the recorded layout under its signature, and the bound storage formats (they
		// pick the module variant)
		FStageGroup Group;
		Group.Signature = Desc.Signature;
		Group.Layout = LayoutFromEntries(Desc.Signature, LayoutFromWords(Desc.LayoutWords), FAnsiStringView(CS->EntryPoint));
		for (const TPair<uint32, uint32>& Pair : Desc.StorageFormats) { Group.StorageFormats.Add({ Pair.Key, GWebGPU.bTier1Formats ? WGPUTextureFormat(Pair.Value) : WebGPUCoreStorageFormat(WGPUTextureFormat(Pair.Value)) }); }
		const uint32 Key = ComputeKey(CS, Group);
		if (Pipelines().Contains(Key))
		{
			ComputeInFlight(-1);
			return;
		}
		FString OverLimit;
		if (ExceedsWorkgroupSizeLimits(CS, OverLimit))
		{
			// Not created; held, as a prewarm that fails validation is: reported when a dispatch needs it
			HoldFailure(Key, Group, FString(ANSI_TO_TCHAR(*CS->EntryPoint)), OverLimit, true);
			++GComputeSkipped;
			ComputeInFlight(-1);
			return;
		}
		FCachedPipeline NewPipeline;
		NewPipeline.Layouts[0] = Group.Layout ? Group.Layout : EmptyLayout();
		NewPipeline.bPending = true;
		WGPUPipelineLayout PipelineLayout = nullptr;
		const WGPUComputePipelineDescriptor PipelineDesc = ComputeDesc(CS, Group, NewPipeline.Layouts, PipelineLayout);
		Pipelines().Add(Key, NewPipeline);
		++GComputeCreated;
		PrewarmStarted();   // r.WebGPU.PrewarmMaxInFlight
		GWebGPUExecutor.BeginAsync();
		WGPUCreateComputePipelineAsyncCallbackInfo Callback = WGPU_CREATE_COMPUTE_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
		Callback.mode = UE::WebGPU::WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
		Callback.userdata1 = reinterpret_cast<void*>(uintptr_t(Key));
		Callback.userdata2 = new FString(ANSI_TO_TCHAR(*CS->EntryPoint));   // for the failed-pipeline line
		Callback.callback = [](WGPUCreatePipelineAsyncStatus Status, WGPUComputePipeline Pipeline, WGPUStringView Message, void* User1, void* User2)
		{
			const TUniquePtr<FString> EntryPoint(static_cast<FString*>(User2));
			// Last, once this callback has filled the cache entry and its counts: the pending count, which the game reads as
			// settled (WebGPUPendingComputePipelines), then the slot, which goes to the next waiting prewarm
			ON_SCOPE_EXIT
			{
				ComputeInFlight(-1);
				if (GComputeInFlight.load() == 0)
				{
					UE_LOGF(LogWebGPU, Display, "WebGPU compute prewarm drained at %.2f s: %d queued, %d created, %d ready before their dispatch, %d late, %d skipped",
						FPlatformTime::Seconds() - GStartTime, GComputeQueued.load(), GComputeCreated.load(), GComputeReady.load(), GComputeLate.load(), GComputeSkipped.load());
				}
				PrewarmCalledBack();
			};
			GWebGPUExecutor.EndAsync();
			const uint32 Key = uint32(uintptr_t(User1));
			TimeCallback(Key, Status == WGPUCreatePipelineAsyncStatus_Success);
			FCachedPipeline* Entry = Pipelines().Find(Key);
			if (Status != WGPUCreatePipelineAsyncStatus_Success)
			{
				// A failure that is held below (validation or internal) is reported as a Warning only by the dispatch that needs it
				// (ReportHeldFailure): a record lists kernels this run may never dispatch, so here it is one Log line
				const bool bHeld = Entry && Entry->bPending && !Entry->Compute
					&& (Status == WGPUCreatePipelineAsyncStatus_ValidationError || Status == WGPUCreatePipelineAsyncStatus_InternalError);
				if (bHeld)
				{
					UE_LOGF(LogWebGPU, Log, "async compute pipeline %08x failed (held until a dispatch needs it): %.*hs", Key, int32(Message.length), Message.data);
				}
				else
				{
					UE_LOGF(LogWebGPU, Warning, "async compute pipeline %08x failed: %.*hs", Key, int32(Message.length), Message.data);
				}
			}
			if (Entry && Entry->bPending)
			{
				Entry->bPending = false;
				if (!Entry->Compute && Status == WGPUCreatePipelineAsyncStatus_Success)
				{
					Entry->Compute = Pipeline;
					Pipeline = nullptr;
					++GComputeReady;
				}
				else if (!Entry->Compute && (Status == WGPUCreatePipelineAsyncStatus_ValidationError || Status == WGPUCreatePipelineAsyncStatus_InternalError))
				{
					// Failed validation (WebKit reports such a failure as an internal error): held and marked, so a dispatch skips it instead of creating the same invalid pipeline and
					// binding it before its error scope answers (that submit's command buffer would be invalid). Only a dispatch that
					// needs it reports it (the page may restart in forward for it): a record lists kernels this run may never
					// dispatch, such as the virtual texture feedback hash table, which WebKit 27 cannot compile and which is not run
					// with r.VT.FeedbackCompaction 0
					HoldFailure(Key, FStageGroup(), *EntryPoint, WebGPUToString(Message).Replace(TEXT("\n"), TEXT(" ")), false);
				}
				else if (!Entry->Compute)
				{
					Pipelines().Remove(Key);   // another failure: the next dispatch makes it synchronously, as without a prewarm
				}
			}
			if (Pipeline)
			{
				wgpuComputePipelineRelease(Pipeline);   // a late dispatch made it already
			}
		};
		TimeRequest(Key, "compute", CS->EntryPoint, FAnsiString());
		WGPUComputePipelineDescriptor Tested = PipelineDesc;
		TestFail(CS, Tested);   // r.WebGPU.TestFailPipeline: prewarmed pipelines too
		wgpuDeviceCreateComputePipelineAsync(GWebGPU.Device, &Tested, Callback);
		wgpuPipelineLayoutRelease(PipelineLayout);
	};
	// r.WebGPU.PrewarmMaxInFlight: it starts now, or when a slot frees (before any waiting render prewarm)
	GWebGPUExecutor.Enqueue([Work = MoveTemp(Work)]() mutable { QueuePrewarm(0, MoveTemp(Work)); });
}

std::atomic<int32> GWantedRenderPipelines{0};
std::atomic<int32> GDrawsSkippedPending{0};

int32 WebGPUWantedRenderPipelines()
{
	return GWantedRenderPipelines.load();
}

int32 WebGPUDrawsSkippedPending()
{
	return GDrawsSkippedPending.load();
}

int32 WebGPUPendingRenderPipelines()
{
	return FPlatformAtomics::AtomicRead(&GPendingPipelines);
}

int32 WebGPUPendingComputePipelines()
{
	return GComputeInFlight.load();
}

int32 WebGPUPendingPrewarms()
{
	return GPrewarmsWaiting.load();
}

void WebGPUTakeRecordedPipelines(TArray<FString>& OutLines)
{
	FScopeLock Lock(&PipelineRecord().Lock);
	OutLines.Append(MoveTemp(PipelineRecord().Lines));
	PipelineRecord().Lines.Reset();
}

void WebGPUPrewarmStats(int32& OutQueued, int32& OutCreated, int32& OutSkipped)
{
	OutQueued = GPrewarmQueued.load();
	OutCreated = GPrewarmCreated.load();
	OutSkipped = GPrewarmSkipped.load();
	UE_LOGF(LogWebGPU, Display, "WebGPU prewarm: %d queued, %d created, %d skipped (%d without a vertex module, %d vertex and %d pixel layouts differing from the record); %d layouts made from the record; of the lines run so far, %d render and compute lines skipped for dynamic offsets other than this device's (%d per stage); at most %d in flight (r.WebGPU.PrewarmMaxInFlight %d)",
		GPrewarmQueued.load(), GPrewarmCreated.load(), GPrewarmSkipped.load(), GPrewarmNoModule.load(), GPrewarmVertexMismatch.load(), GPrewarmPixelMismatch.load(),
		GPrewarmRebuiltLayouts.load(), GPrewarmOtherDynamicOffsets.load(), WebGPUDynamicUniformsPerStageInUse(), GPrewarmInFlightPeak.load(),
		CVarPrewarmMaxInFlight.GetValueOnAnyThread());
	// Of the pipelines the prewarm created, how many a draw has asked for so far; the rest were compiled for nothing (or not
	// yet drawn), and the draws' own creations are the pipelines no prewarm made (UE-413628: a recorded key no draw of this
	// device asks for shows as created and never asked for)
	UE_LOGF(LogWebGPU, Display, "WebGPU prewarm use: %d of %d created asked for by a draw so far; %d render pipelines created by draws",
		GPrewarmDrawn.load(), GPrewarmCreated.load(), GDrawCreated.load());
	if (GPrewarmUnboundQueued.load() > 0)
	{
		UE_LOGF(LogWebGPU, Display, "WebGPU prewarm with unbound layouts (PSO cache): %d queued, %d created, %d skipped for a storage texture; %d of the created asked for by a draw so far",
			GPrewarmUnboundQueued.load(), GPrewarmUnboundCreated.load(), GPrewarmUnboundStorage.load(), GPrewarmUnboundDrawn.load());
	}
	// The compute counts here too: the "drained" line comes only from a compute creation's callback, so a part whose compute
	// lines were all skipped or already made prints none
	if (GComputeQueued.load() > 0)
	{
		UE_LOGF(LogWebGPU, Display, "WebGPU compute prewarm: %d queued, %d created, %d ready before their dispatch, %d late so far, %d skipped",
			GComputeQueued.load(), GComputeCreated.load(), GComputeReady.load(), GComputeLate.load(), GComputeSkipped.load());
	}
}

uint32 WebGPUTextureFormatFor(EPixelFormat Format, ETextureCreateFlags Flags)
{
	if (Format == PF_Unknown)
	{
		return uint32(WGPUTextureFormat_Undefined);
	}
	// As texture creation picks it (WebGPUResources.cpp): the sRGB format when the flags ask for it and the format has one
	const FWebGPUFormatInfo& Info = WebGPUGetFormat(Format);
	const bool bSRGB = EnumHasAnyFlags(Flags, TexCreate_SRGB) && Info.SrgbFormat != WGPUTextureFormat_Undefined;
	return uint32(bSRGB ? Info.SrgbFormat : Info.Format);
}
