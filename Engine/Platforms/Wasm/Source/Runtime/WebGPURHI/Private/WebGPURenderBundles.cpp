// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Render bundles (WebGPURenderBundles.h).

#include "WebGPURenderBundles.h"
#include "WebGPUStats.h"
#include "WebGPUBindGroups.h"
#include "WebGPUDebugDump.h"
#include "HAL/IConsoleManager.h"
#include "Hash/CityHash.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include <atomic>


namespace UE::WebGPU
{
	namespace
	{
		TAutoConsoleVariable<int32> CVarRenderBundles(
			TEXT("r.WebGPU.RenderBundles"), -1,
			TEXT("1: draw sequences of a render pass that repeat from frame to frame are recorded once into render bundles and")
			TEXT(" replayed with executeBundles (the implementation validates a bundle once instead of every command). Needs stable")
			TEXT(" uniform offsets to repeat (r.WebGPU.StableUniformSlots). Read at each render pass's begin. 0: off. -1 (default): on")
			TEXT(" for the mobile feature level (forward and deferred), off on the desktop tier, where it measured no gain yet, and")
			TEXT(" off on WebKit (Safari and every iOS browser), where bundles corrupt the frame. -WebGPURenderBundles=0|1 on the")
			TEXT(" command line wins over this"),
			ECVF_Default);

		TAutoConsoleVariable<int32> CVarRenderBundleMinDraws(
			TEXT("r.WebGPU.RenderBundles.MinDraws"), 4,
			TEXT("The fewest draws a segment between pass-level commands needs to become a render bundle (each executeBundles has a")
			TEXT(" fixed cost, so short segments are encoded directly)"),
			ECVF_Default);

		TAutoConsoleVariable<int32> CVarRenderBundleRepeatFrames(
			TEXT("r.WebGPU.RenderBundles.RepeatFrames"), 2,
			TEXT("A segment becomes a render bundle when it is seen again within this many frames (a resource pool that cycles")
			TEXT(" through several buffers repeats a segment only every few frames)"),
			ECVF_Default);

		TAutoConsoleVariable<int32> CVarRenderBundleReadOnlyPasses(
			TEXT("r.WebGPU.RenderBundles.ReadOnlyPasses"), -1,
			TEXT("Whether a render pass that attaches its depth or stencil read-only records render bundles. A browser that takes")
			TEXT(" every bundle as writing depth and stencil, whatever its depthReadOnly and stencilReadOnly say, rejects each")
			TEXT(" submission that executes one in such a pass, with all the work recorded in it. -1 (default): a check on the")
			TEXT(" device decides (an empty read-only bundle executed in a read-only pass inside error scopes, never")
			TEXT(" submitted; started by the first pass that may record bundles while this is -1, once per device). Until it answers, and where it fails, those passes")
			TEXT(" encode their draws directly; once the browser honours the flags the check passes and nothing is held back. 0:")
			TEXT(" never. 1: always. Read at each render pass's begin; -WebGPURenderBundles=0 still wins"),
			ECVF_Default);

		TAutoConsoleVariable<int32> CVarRenderBundleChunkDraws(
			TEXT("r.WebGPU.RenderBundles.ChunkDraws"), 16,
			TEXT("Segments are also cut where their content says so, so they line up again after a draw comes or goes earlier in a")
			TEXT(" pass (the engine splits mesh passes into parallel lists of equal counts, so one visibility change moved every")
			TEXT(" list's start): before a pipeline change, and after a draw whose hash picks it, about one in this many. 0: only at")
			TEXT(" pass-level commands"),
			ECVF_Default);

		TAutoConsoleVariable<int32> CVarRenderBundleMax(
			TEXT("r.WebGPU.RenderBundles.Max"), 4096,
			TEXT("The most render bundles kept at once (a bundle keeps what it binds alive); past it no new bundle is recorded until")
			TEXT(" unused ones age out"),
			ECVF_Default);

		// A segment's words: the pass layout first (Words[0] low byte is its length), then the commands
		enum EOp : uint8 { OpPipeline = 1, OpBindGroup, OpVertex, OpIndex, OpDraw, OpDrawIndexed };

		/** Bundles unused this many frames are dropped; a segment seen once is forgotten after the repeat window */
		constexpr uint32 BundleMaxAgeFrames = 120;

		uint32 RepeatFrames()
		{
			return uint32(FMath::Clamp(CVarRenderBundleRepeatFrames.GetValueOnAnyThread(), 1, 60));
		}

		/**
		 * The read-only bundle check (r.WebGPU.RenderBundles.ReadOnlyPasses -1): None until it is started (StartReadOnlyCheckIfNeeded),
		 * Pending while its error scopes are out, then Honoured or Ignored; Pending counts as Ignored. A result belongs to the
		 * device it checked. Executor (the scopes' callbacks run there too)
		 */
		enum class EReadOnlyCheck : uint8 { None, Pending, Honoured, Ignored };
		std::atomic<uint8> GReadOnlyCheck{ uint8(EReadOnlyCheck::None) };
		WGPUDevice GReadOnlyCheckDevice = nullptr;

		struct FReadOnlyCheckRequest
		{
			WGPUDevice Device = nullptr;
			uint64 IssuedCycles = 0;
			double SetupMicros = 0.0;
			bool bRan = false;          // the pass with the bundle was encoded (every object it needs was made)
			int32 Outstanding = 2;      // scopes not answered yet: validation (inner) and internal (outer)
			int32 FailedStatus = 0;     // the status of a pop that did not succeed
			int32 ErrorType = 0;        // the type a pop reported first (emdawnwebgpu also reports a rejected pop as 5)
		};


		/**
		 * Executor, from StartReadOnlyCheckIfNeeded: executes an empty bundle made with depthReadOnly and
		 * stencilReadOnly in a pass that attaches a 1x1 depth24plus-stencil8 target read-only for both aspects, inside a
		 * validation error scope and an internal one (a browser may report this failure as internal), and finishes the command
		 * buffer without submitting it (an encoder reports at finish). No error is taken as the device honouring a bundle's read-only flags.
		 * The answer comes with the scopes' pops, about a frame later. Until the answer, read-only passes record nothing (no
		 * sightings, no bundles). After an honoured answer they record from the next pass that begins; after any other answer
		 * they keep encoding directly. Both aspects are read-only together, so either dropped
		 * flag fails it; an implementation that honoured the flags only as a pair would pass it and still reject a pass with
		 * one read-only aspect, which its first WebGPU error would show
		 */
		void BeginReadOnlyCheck()
		{
			GReadOnlyCheckDevice = GWebGPU.Device;
			GReadOnlyCheck.store(uint8(EReadOnlyCheck::Pending));
			FReadOnlyCheckRequest* Request = new FReadOnlyCheckRequest;
			Request->Device = GWebGPU.Device;
			Request->IssuedCycles = FPlatformTime::Cycles64();
			wgpuDevicePushErrorScope(GWebGPU.Device, WGPUErrorFilter_Internal);
			wgpuDevicePushErrorScope(GWebGPU.Device, WGPUErrorFilter_Validation);
			WGPUTextureDescriptor TextureDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
			TextureDesc.label = WebGPUString("ReadOnlyBundleCheck");
			TextureDesc.size = { 1, 1, 1 };
			TextureDesc.format = WGPUTextureFormat_Depth24PlusStencil8;
			TextureDesc.usage = WGPUTextureUsage_RenderAttachment;
			WGPUTexture Texture = wgpuDeviceCreateTexture(GWebGPU.Device, &TextureDesc);
			WGPUTextureView View = Texture ? wgpuTextureCreateView(Texture, nullptr) : nullptr;
			WGPURenderBundleEncoderDescriptor BundleDesc = WGPU_RENDER_BUNDLE_ENCODER_DESCRIPTOR_INIT;
			BundleDesc.depthStencilFormat = WGPUTextureFormat_Depth24PlusStencil8;
			BundleDesc.depthReadOnly = true;
			BundleDesc.stencilReadOnly = true;
			WGPURenderBundleEncoder BundleEncoder = wgpuDeviceCreateRenderBundleEncoder(GWebGPU.Device, &BundleDesc);
			WGPURenderBundle Bundle = BundleEncoder ? wgpuRenderBundleEncoderFinish(BundleEncoder, nullptr) : nullptr;
			if (BundleEncoder)
			{
				wgpuRenderBundleEncoderRelease(BundleEncoder);
			}
			if (View && Bundle)
			{
				Request->bRan = true;
				WGPURenderPassDepthStencilAttachment Depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
				Depth.view = View;
				Depth.depthReadOnly = true;
				Depth.stencilReadOnly = true;
				Depth.depthClearValue = 0.0f;   // the browser rejects the descriptor default (NaN) even when it is unused
				WGPURenderPassDescriptor PassDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
				PassDesc.depthStencilAttachment = &Depth;
				WGPUCommandEncoder Encoder = wgpuDeviceCreateCommandEncoder(GWebGPU.Device, nullptr);
				WGPURenderPassEncoder Pass = wgpuCommandEncoderBeginRenderPass(Encoder, &PassDesc);
				wgpuRenderPassEncoderExecuteBundles(Pass, 1, &Bundle);
				wgpuRenderPassEncoderEnd(Pass);
				wgpuRenderPassEncoderRelease(Pass);
				WGPUCommandBuffer Commands = wgpuCommandEncoderFinish(Encoder, nullptr);   // never submitted
				if (Commands)
				{
					wgpuCommandBufferRelease(Commands);
				}
				wgpuCommandEncoderRelease(Encoder);
			}
			if (Bundle)
			{
				wgpuRenderBundleRelease(Bundle);
			}
			if (View)
			{
				wgpuTextureViewRelease(View);
			}
			if (Texture)
			{
				wgpuTextureRelease(Texture);
			}
			Request->SetupMicros = FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Request->IssuedCycles) * 1000.0;
			WGPUPopErrorScopeCallbackInfo Info = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
			Info.mode = UE::WebGPU::WebGPUExecutorCallbackMode();   // runs on the executor (WebGPUPrivate.h)
			Info.userdata1 = Request;
			Info.callback = [](WGPUPopErrorScopeStatus Status, WGPUErrorType Type, WGPUStringView Message, void* User1, void*)
			{
				GWebGPUExecutor.EndAsync();
				FReadOnlyCheckRequest* Answer = static_cast<FReadOnlyCheckRequest*>(User1);
				if (Status != WGPUPopErrorScopeStatus_Success)
				{
					Answer->FailedStatus = int32(Status);
				}
				else if (Type != WGPUErrorType_NoError && Answer->ErrorType == 0)
				{
					// The browser's message stays out of the console line: where the flags are ignored it is the text of the
					// rejection this gate prevents, and a search of the console for it must find real rejections only
					Answer->ErrorType = int32(Type);
					UE_LOGF(LogWebGPU, Verbose, "WebGPU read-only bundle check, type %d: %ls", int32(Type), *WebGPUToString(Message).Replace(TEXT("\n"), TEXT(" ")));
				}
				if (--Answer->Outstanding > 0)
				{
					return;   // the other scope's answer is still to come
				}
				const FReadOnlyCheckRequest Checked = MoveTemp(*Answer);
				delete Answer;
				if (!Checked.Device || Checked.Device != GWebGPU.Device || Checked.Device != GReadOnlyCheckDevice)
				{
					return;   // a device that is gone (shutdown) or was replaced: the answer applies to nothing
				}
				const bool bHonoured = Checked.bRan && Checked.FailedStatus == 0 && Checked.ErrorType == 0;
				GReadOnlyCheck.store(uint8(bHonoured ? EReadOnlyCheck::Honoured : EReadOnlyCheck::Ignored));
				const double AnswerMs = FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Checked.IssuedCycles);
				const FString Why = bHonoured ? FString(TEXT("an empty bundle read-only for depth and stencil was accepted in a read-only pass"))
					: !Checked.bRan ? FString(TEXT("the check could not be encoded"))
					: Checked.FailedStatus != 0 ? FString::Printf(TEXT("a pop failed, status %d"), Checked.FailedStatus)
					: FString::Printf(TEXT("the check failed, type %d"), Checked.ErrorType);
				PrintConsoleLine(FString::Printf(TEXT("WebGPU render bundles in passes with read-only depth or stencil: %s (%s; check %.0f us on the executor, answered in %.1f ms)%s"),
					bHonoured ? TEXT("on") : TEXT("off"), *Why, Checked.SetupMicros, AnswerMs,
					bHonoured ? TEXT("") : TEXT("; those passes encode their draws directly")));
			};
			for (int32 Scope = 0; Scope < 2; ++Scope)   // validation, then internal
			{
				GWebGPUExecutor.BeginAsync();   // native Dawn: the executor polls ProcessEvents while a pop is outstanding
				wgpuDevicePopErrorScope(GWebGPU.Device, Info);
			}
		}

		/** Executor, at a pass that may record: starts the check where the console variable asks for it and none ran on this device */
		void StartReadOnlyCheckIfNeeded()
		{
			if (CVarRenderBundleReadOnlyPasses.GetValueOnAnyThread() >= 0 || !GWebGPU.Device)
			{
				return;
			}
			if (GReadOnlyCheckDevice != GWebGPU.Device || EReadOnlyCheck(GReadOnlyCheck.load()) == EReadOnlyCheck::None)
			{
				BeginReadOnlyCheck();
			}
		}

		/** Whether a pass that attaches depth or stencil read-only may record bundles (r.WebGPU.RenderBundles.ReadOnlyPasses) */
		bool ReadOnlyPassesRecord()
		{
			const int32 Value = CVarRenderBundleReadOnlyPasses.GetValueOnAnyThread();
			return Value > 0 || (Value < 0 && GReadOnlyCheckDevice == GWebGPU.Device && EReadOnlyCheck(GReadOnlyCheck.load()) == EReadOnlyCheck::Honoured);
		}

		struct FRecorder
		{
			bool bPass = false;        // the open pass records segments
			bool bDirect = false;      // FBundleDirectScope: straight into the pass
			bool bInDraw = false;      // between a draw's BundleDrawBegin and its draw (PrepareDraw checked the pipeline already)
			bool bCacheable = true;    // the open segment binds only objects that outlive the submission
			int32 Draws = 0;
			int32 DrawEnd = 0;         // Words after the last draw: commands past it belong to a draw not recorded yet
			int32 PreambleEnd = 0;     // Words after the preamble (the pass's bound state when the segment began)
			TArray<uint64> Words;
			TArray<uint64> Layout;     // the open pass's layout words
			TArray<WGPUTextureFormat, TInlineAllocator<8>> ColorFormats;
			WGPUTextureFormat DepthFormat = WGPUTextureFormat_Undefined;
			uint32 SampleCount = 1;
			bool bDepthReadOnly = false;
			bool bStencilReadOnly = false;
			// the pass-level state bundles inherit, as last applied to the open pass
			bool bStencilKnown = false;
			uint32 Stencil = 0;
			bool bBlendKnown = false;
			FLinearColor Blend = FLinearColor::White;
		};
		FRecorder GRec;

		struct FBundle
		{
			WGPURenderBundle Bundle = nullptr;   // null while the segment was seen only once
			TArray<uint64> Words;
			uint32 LastSeen = 0;
			int32 Draws = 0;
		};
		TMap<uint64, FBundle> GBundles;
		int32 GNumBundles = 0;
		TMap<const void*, TArray<uint64>> GUsers;   // handle -> keys of the bundles that use it
		TArray<WGPURenderBundle> GRetired;          // released after the next submit
		uint32 GFrame = 1;
		uint32 GLastEviction = 0;

		template <typename T>
		T AsHandle(uint64 Word);

		/**
		 * -WebGPUStats: per render pass, the draws of its segments by outcome, and for a segment that missed, what differs from
		 * the segment at the same place in the pass the frame before (the first differing word), logged as WEBGPU_BUNDLE_PASS
		 * lines for the passes with the most draws that a bundle did not cover
		 */
		enum EMiss : uint8 { MissNew, MissLayout, MissShape, MissPipeline, MissGroupVS, MissGroupPS, MissOffsetVS, MissOffsetPS, MissVertexBuffer,
			MissIndexBuffer, MissBufferOffset, MissDraw, MissLength, MissNum };
		const TCHAR* const MissNames[MissNum] = { TEXT("new"), TEXT("layout"), TEXT("shape"), TEXT("pipeline"), TEXT("group_vs"), TEXT("group_ps"),
			TEXT("offset_vs"), TEXT("offset_ps"), TEXT("vbuffer"), TEXT("ibuffer"), TEXT("vb_offset"), TEXT("draw"), TEXT("length") };
		struct FPassDiag
		{
			uint64 Hit = 0, Small = 0, NoCache = 0, MidDraw = 0;
			uint64 Miss[MissNum] = {};
		};
		TMap<FString, FPassDiag> GDiag;
		struct FLastSegment { TArray<uint64> Words; uint32 Frame = 0; };
		TMap<uint64, FLastSegment> GLastSegments;   // by hash(pass name, segment index in the pass)
		FString GPassName;              // the pass's name, then '#' and how many passes of that name came before it this frame
		int32 GPassSegment = 0;
		TMap<FString, int32> GPassNameCounts;   // this frame's
		TMap<FString, uint64> GGroupChanges;     // "stage/binding/field[:buffer]" -> draws, for group and vertex-buffer misses
		uint32 GLastDiagReport = 0;

		int32 CommandWords(uint64 Head)
		{
			switch (uint8(Head))
			{
			case OpPipeline: return 2;
			case OpBindGroup: return 2 + int32(((Head >> 16) + 1) / 2);
			case OpVertex: case OpIndex: return 4;
			case OpDraw: return 3;
			case OpDrawIndexed: return 4;
			default: return 1;
			}
		}

		EMiss ClassifyMiss(const TArray<uint64>& Now, const TArray<uint64>& Last, int32& OutWord)
		{
			OutWord = -1;
			const int32 Layout = int32(Now[0] & 0xff);
			if (Last.Num() < Layout || FMemory::Memcmp(Now.GetData(), Last.GetData(), Layout * sizeof(uint64)) != 0)
			{
				return MissLayout;
			}
			for (int32 Index = Layout; Index < Now.Num() && Index < Last.Num();)
			{
				if (Now[Index] != Last[Index])
				{
					return MissShape;   // another command, slot, group index or offset count
				}
				const int32 Words = CommandWords(Now[Index]);
				for (int32 Word = 1; Word < Words && Index + Word < Now.Num() && Index + Word < Last.Num(); ++Word)
				{
					if (Now[Index + Word] != Last[Index + Word])
					{
						OutWord = Index + Word;
						switch (uint8(Now[Index]))
						{
						case OpPipeline: return MissPipeline;
						case OpBindGroup:
						{
							const bool bPixel = ((Now[Index] >> 8) & 0xff) != 0;
							return Word == 1 ? (bPixel ? MissGroupPS : MissGroupVS) : (bPixel ? MissOffsetPS : MissOffsetVS);
						}
						case OpVertex: return Word == 1 ? MissVertexBuffer : MissBufferOffset;
						case OpIndex: return Word == 1 ? MissIndexBuffer : MissBufferOffset;
						default: return MissDraw;
						}
					}
				}
				Index += Words;
			}
			return MissLength;
		}

		void NoteSegmentDiag(int32 Draws, bool bSmall, bool bNoCache, bool bMidDraw, bool bHit)
		{
			FPassDiag& Diag = GDiag.FindOrAdd(GPassName);
			const uint64 Key = HashCombineFast(GetTypeHash(GPassName), uint32(GPassSegment++));
			if (bSmall) { Diag.Small += Draws; return; }
			if (bNoCache) { Diag.NoCache += Draws; return; }
			if (bMidDraw) { Diag.MidDraw += Draws; return; }
			FLastSegment& Last = GLastSegments.FindOrAdd(Key);
			if (bHit)
			{
				Diag.Hit += Draws;
			}
			else
			{
				int32 Word = -1;
				const EMiss Miss = Last.Words.Num() ? ClassifyMiss(GRec.Words, Last.Words, Word) : MissNew;
				Diag.Miss[Miss] += Draws;
				uint32 Binding = 0, Field = 0;
				FString BufferName;
				static const TCHAR* const Fields[7] = { TEXT("layout"), TEXT("buffer"), TEXT("offset"), TEXT("size"), TEXT("sampler"), TEXT("view"), TEXT("entries") };
				if ((Miss == MissGroupVS || Miss == MissGroupPS) && Word > 0
					&& DescribeGroupChange(AsHandle<WGPUBindGroup>(GRec.Words[Word]), AsHandle<WGPUBindGroup>(Last.Words[Word]), Binding, Field, BufferName))
				{
					GGroupChanges.FindOrAdd(FString::Printf(TEXT("%s/b%u/%s%s%s"), Miss == MissGroupPS ? TEXT("ps") : TEXT("vs"), Binding,
						Fields[FMath::Min<uint32>(Field, 6)], BufferName.IsEmpty() ? TEXT("") : TEXT(":"), *BufferName)) += Draws;
				}
				else if (Miss == MissVertexBuffer && Word > 0)
				{
					const FString Name = TrackedBufferName(AsHandle<WGPUBuffer>(GRec.Words[Word]));
					GGroupChanges.FindOrAdd(FString::Printf(TEXT("vb%u:%s"), uint32(GRec.Words[Word - 1] >> 8), Name.IsEmpty() ? TEXT("?") : *Name)) += Draws;
				}
			}
			Last.Words = GRec.Words;
			Last.Frame = GFrame;
		}

		void ReportDiag()
		{
			const uint32 Frames = GFrame - GLastDiagReport;
			if (!FSubmitStats::Enabled() || Frames < uint32(FMath::Max(FSubmitStats::Interval(), 1)))
			{
				return;
			}
			GLastDiagReport = GFrame;
			TArray<TPair<FString, FPassDiag>> Passes;
			for (const TPair<FString, FPassDiag>& Pair : GDiag) { Passes.Add(Pair); }
			auto Uncovered = [](const FPassDiag& D) { uint64 Sum = D.NoCache + D.MidDraw; for (uint64 Miss : D.Miss) { Sum += Miss; } return Sum; };
			Passes.Sort([&](const TPair<FString, FPassDiag>& A, const TPair<FString, FPassDiag>& B) { return Uncovered(A.Value) > Uncovered(B.Value); });
			for (int32 Index = 0; Index < FMath::Min(Passes.Num(), 16); ++Index)
			{
				const FPassDiag& D = Passes[Index].Value;
				FString Misses;
				for (int32 Miss = 0; Miss < MissNum; ++Miss)
				{
					Misses += FString::Printf(TEXT(" %s=%.1f"), MissNames[Miss], double(D.Miss[Miss]) / Frames);
				}
				UE_LOGF(LogWebGPU, Display, "WEBGPU_BUNDLE_PASS frame=%u pass=%ls hit=%.1f small=%.1f nocache=%.1f mid_draw=%.1f%ls", GFrame,
					*Passes[Index].Key.Replace(TEXT(" "), TEXT("_")), double(D.Hit) / Frames, double(D.Small) / Frames, double(D.NoCache) / Frames,
					double(D.MidDraw) / Frames, *Misses);
			}
			GDiag.Reset();
			GGroupChanges.ValueSort([](uint64 A, uint64 B) { return A > B; });
			FString Changes;
			int32 Listed = 0;
			for (const TPair<FString, uint64>& Pair : GGroupChanges)
			{
				if (Listed++ == 14) { break; }
				Changes += FString::Printf(TEXT(" %s=%.1f"), *Pair.Key.Replace(TEXT(" "), TEXT("_")), double(Pair.Value) / Frames);
			}
			UE_LOGF(LogWebGPU, Display, "WEBGPU_BUNDLE_GROUPS frame=%u%ls", GFrame, *Changes);
			GGroupChanges.Reset();
			for (auto It = GLastSegments.CreateIterator(); It; ++It)
			{
				if (GFrame - It.Value().Frame > 2) { It.RemoveCurrent(); }
			}
		}

		bool Recording()
		{
			return GRec.bPass && !GRec.bDirect;
		}

		uint64 Handle(const void* Pointer)
		{
			return uint64(uintptr_t(Pointer));
		}

		void AddPipeline(WGPURenderPipeline Pipeline)
		{
			GRec.Words.Add(OpPipeline);
			GRec.Words.Add(Handle(Pipeline));
		}

		void AddBindGroup(uint32 GroupIndex, WGPUBindGroup BindGroup, size_t OffsetCount, const uint32* Offsets, bool bCacheable)
		{
			GRec.bCacheable &= bCacheable;
			GRec.Words.Add(OpBindGroup | (uint64(GroupIndex & 0xff) << 8) | (uint64(OffsetCount) << 16));
			GRec.Words.Add(Handle(BindGroup));
			for (size_t Index = 0; Index < OffsetCount; Index += 2)
			{
				GRec.Words.Add(uint64(Offsets[Index]) | (Index + 1 < OffsetCount ? uint64(Offsets[Index + 1]) << 32 : 0));
			}
		}

		void AddBuffer(EOp Op, uint32 SlotOrFormat, WGPUBuffer Buffer, uint64 Offset, uint64 Size)
		{
			GRec.Words.Add(Op | (uint64(SlotOrFormat) << 8));
			GRec.Words.Add(Handle(Buffer));
			GRec.Words.Add(Offset);
			GRec.Words.Add(Size);
		}

		/** The segment's first command: the layout, then the preamble (what the pass has bound) */
		void BeginSegmentWords()
		{
			if (GRec.Words.Num() != 0)
			{
				return;
			}
			GRec.Words.Append(GRec.Layout);   // keeps the array's allocation from segment to segment
			GRec.bCacheable = true;
			FPassBindingState Bound;
			GetPassBindingState(Bound);
			if (Bound.Pipeline)
			{
				AddPipeline(Bound.Pipeline);
			}
			for (uint32 Group = 0; Group < 2; ++Group)
			{
				if (Bound.Groups[Group])
				{
					AddBindGroup(Group, Bound.Groups[Group], Bound.Offsets[Group].Num(), Bound.Offsets[Group].GetData(), Bound.bGroupCacheable[Group]);
				}
			}
			for (uint32 Slot = 0; Slot < uint32(MaxStreams + 1); ++Slot)
			{
				if (Bound.Vertex[Slot].Buffer)
				{
					AddBuffer(OpVertex, Slot, Bound.Vertex[Slot].Buffer, Bound.Vertex[Slot].Offset, WGPU_WHOLE_SIZE);
				}
			}
			if (Bound.Index)
			{
				AddBuffer(OpIndex, uint32(Bound.IndexFormat), Bound.Index, Bound.IndexOffset, WGPU_WHOLE_SIZE);
			}
			GRec.PreambleEnd = GRec.Words.Num();
			GRec.DrawEnd = GRec.Words.Num();
		}

		template <typename T>
		T AsHandle(uint64 Word)
		{
			return reinterpret_cast<T>(uintptr_t(Word));
		}

		/** Calls Func(word index) for each handle word of the commands from Start */
		template <typename TFunc>
		void ForEachHandleWord(const TArray<uint64>& Words, int32 Start, TFunc&& Func)
		{
			for (int32 Index = Start; Index < Words.Num();)
			{
				const uint64 Head = Words[Index];
				switch (uint8(Head))
				{
				case OpPipeline: Func(Index + 1); Index += 2; break;
				case OpBindGroup: Func(Index + 1); Index += 2 + int32(((Head >> 16) + 1) / 2); break;
				case OpVertex: case OpIndex: Func(Index + 1); Index += 4; break;
				case OpDraw: Index += 3; break;
				case OpDrawIndexed: Index += 4; break;
				default: checkNoEntry(); return;
				}
			}
		}

		struct FPassTarget
		{
			WGPURenderPassEncoder Pass;
			void Pipeline(WGPURenderPipeline P) const { wgpuRenderPassEncoderSetPipeline(Pass, P); }
			void Group(uint32 Index, WGPUBindGroup G, size_t Count, const uint32* Offsets) const { wgpuRenderPassEncoderSetBindGroup(Pass, Index, G, Count, Offsets); }
			void Vertex(uint32 Slot, WGPUBuffer B, uint64 Offset, uint64 Size) const { wgpuRenderPassEncoderSetVertexBuffer(Pass, Slot, B, Offset, Size); }
			void Index(WGPUBuffer B, WGPUIndexFormat Format, uint64 Offset, uint64 Size) const { wgpuRenderPassEncoderSetIndexBuffer(Pass, B, Format, Offset, Size); }
			void Draw(uint32 A, uint32 B, uint32 C, uint32 D) const { wgpuRenderPassEncoderDraw(Pass, A, B, C, D); }
			void DrawIndexed(uint32 A, uint32 B, uint32 C, int32 D, uint32 E) const { wgpuRenderPassEncoderDrawIndexed(Pass, A, B, C, D, E); }
		};

		struct FBundleTarget
		{
			WGPURenderBundleEncoder Encoder;
			void Pipeline(WGPURenderPipeline P) const { wgpuRenderBundleEncoderSetPipeline(Encoder, P); }
			void Group(uint32 Index, WGPUBindGroup G, size_t Count, const uint32* Offsets) const { wgpuRenderBundleEncoderSetBindGroup(Encoder, Index, G, Count, Offsets); }
			void Vertex(uint32 Slot, WGPUBuffer B, uint64 Offset, uint64 Size) const { wgpuRenderBundleEncoderSetVertexBuffer(Encoder, Slot, B, Offset, Size); }
			void Index(WGPUBuffer B, WGPUIndexFormat Format, uint64 Offset, uint64 Size) const { wgpuRenderBundleEncoderSetIndexBuffer(Encoder, B, Format, Offset, Size); }
			void Draw(uint32 A, uint32 B, uint32 C, uint32 D) const { wgpuRenderBundleEncoderDraw(Encoder, A, B, C, D); }
			void DrawIndexed(uint32 A, uint32 B, uint32 C, int32 D, uint32 E) const { wgpuRenderBundleEncoderDrawIndexed(Encoder, A, B, C, D, E); }
		};

		template <typename TTarget>
		void Replay(const TArray<uint64>& Words, int32 Start, const TTarget& Target)
		{
			TArray<uint32, TInlineAllocator<16>> Offsets;
			for (int32 Index = Start; Index < Words.Num();)
			{
				const uint64 Head = Words[Index];
				switch (uint8(Head))
				{
				case OpPipeline:
					Target.Pipeline(AsHandle<WGPURenderPipeline>(Words[Index + 1]));
					Index += 2;
					break;
				case OpBindGroup:
				{
					const uint32 Count = uint32(Head >> 16);
					Offsets.SetNumUninitialized(Count);
					for (uint32 Offset = 0; Offset < Count; ++Offset)
					{
						const uint64 Pair = Words[Index + 2 + int32(Offset / 2)];
						Offsets[Offset] = uint32(Offset & 1 ? Pair >> 32 : Pair);
					}
					Target.Group(uint32((Head >> 8) & 0xff), AsHandle<WGPUBindGroup>(Words[Index + 1]), Count, Offsets.GetData());
					Index += 2 + int32((Count + 1) / 2);
					break;
				}
				case OpVertex:
					Target.Vertex(uint32(Head >> 8), AsHandle<WGPUBuffer>(Words[Index + 1]), Words[Index + 2], Words[Index + 3]);
					Index += 4;
					break;
				case OpIndex:
					Target.Index(AsHandle<WGPUBuffer>(Words[Index + 1]), WGPUIndexFormat(Head >> 8), Words[Index + 2], Words[Index + 3]);
					Index += 4;
					break;
				case OpDraw:
					Target.Draw(uint32(Words[Index + 1]), uint32(Words[Index + 1] >> 32), uint32(Words[Index + 2]), uint32(Words[Index + 2] >> 32));
					Index += 3;
					break;
				case OpDrawIndexed:
					Target.DrawIndexed(uint32(Words[Index + 1]), uint32(Words[Index + 1] >> 32), uint32(Words[Index + 2]), int32(uint32(Words[Index + 2] >> 32)), uint32(Words[Index + 3]));
					Index += 4;
					break;
				default:
					checkNoEntry();
					return;
				}
			}
		}

		WGPURenderBundle RecordBundle(const TArray<uint64>& Words, int32 Start)
		{
			WGPURenderBundleEncoderDescriptor Desc = WGPU_RENDER_BUNDLE_ENCODER_DESCRIPTOR_INIT;
			Desc.colorFormatCount = GRec.ColorFormats.Num();
			Desc.colorFormats = GRec.ColorFormats.GetData();
			Desc.depthStencilFormat = GRec.DepthFormat;
			Desc.sampleCount = GRec.SampleCount;
			Desc.depthReadOnly = GRec.bDepthReadOnly;
			Desc.stencilReadOnly = GRec.bStencilReadOnly;
			WGPURenderBundleEncoder Encoder = wgpuDeviceCreateRenderBundleEncoder(GWebGPU.Device, &Desc);
			if (!Encoder)
			{
				return nullptr;
			}
			Replay(Words, Start, FBundleTarget{ Encoder });
			WGPURenderBundle Bundle = wgpuRenderBundleEncoderFinish(Encoder, nullptr);
			wgpuRenderBundleEncoderRelease(Encoder);
			return Bundle;
		}

		void DropEntry(uint64 Key)
		{
			FBundle Removed;
			if (!GBundles.RemoveAndCopyValue(Key, Removed))
			{
				return;
			}
			if (!Removed.Bundle)
			{
				return;   // a sighting: no handle index, nothing to release
			}
			--GNumBundles;
			GRetired.Add(Removed.Bundle);
			FSubmitStats::Add(EStat::BundlesDropped);
			ForEachHandleWord(Removed.Words, int32(Removed.Words[0] & 0xff), [&](int32 WordIndex)
			{
				const void* Used = AsHandle<const void*>(Removed.Words[WordIndex]);
				if (TArray<uint64>* Keys = GUsers.Find(Used))
				{
					Keys->RemoveSingleSwap(Key);
					if (Keys->IsEmpty()) { GUsers.Remove(Used); }
				}
			});
		}

		/**
		 * Encodes the open segment: as a bundle when it repeats, otherwise straight into the pass. bDrawStart: called by the
		 * draw being prepared right before it records its pipeline, so a bundle (which leaves nothing bound) may end here
		 */
		void Flush(bool bDrawStart = false)
		{
			if (GRec.Words.Num() == 0)
			{
				return;
			}
			FExecState& S = Exec();
			// a break inside a draw (a handle released while its groups are built): the draw has checked its pipeline and
			// may have recorded state, so this segment is encoded directly and nothing bound is forgotten; the pass keeps that
			// state for the rest of the draw (the next segment's preamble)
			const bool bMidDraw = (GRec.bInDraw && !bDrawStart) || GRec.Words.Num() > GRec.DrawEnd;
			const int32 Start = int32(GRec.Words[0] & 0xff);
			const int32 PreambleEnd = GRec.PreambleEnd;
			const int32 Draws = GRec.Draws;
			ON_SCOPE_EXIT
			{
				GRec.Words.Reset();
				GRec.Draws = 0;
				GRec.DrawEnd = 0;
				GRec.PreambleEnd = 0;
				GRec.bCacheable = true;
			};
			FSubmitStats::Add(EStat::BundleSegments);
			if (!S.Pass)
			{
				return;   // no pass to encode into (cannot happen: the pass's end encodes its segment first)
			}
			const bool bSmall = Draws < FMath::Max(1, CVarRenderBundleMinDraws.GetValueOnAnyThread());
			bool bHit = false;
			ON_SCOPE_EXIT
			{
				if (FSubmitStats::Enabled())
				{
					NoteSegmentDiag(Draws, bSmall, !GRec.bCacheable, bMidDraw, bHit);   // runs before the words are reset (declared later)
				}
			};
			if (GRec.bCacheable && !bMidDraw && !bSmall)
			{
				const uint64 Key = CityHash64(reinterpret_cast<const char*>(GRec.Words.GetData()), GRec.Words.Num() * sizeof(uint64));
				FBundle* Found = GBundles.Find(Key);
				if (Found && Found->Words == GRec.Words)
				{
					if (!Found->Bundle && GFrame - Found->LastSeen <= RepeatFrames() && GNumBundles < CVarRenderBundleMax.GetValueOnAnyThread())
					{
						Found->Bundle = RecordBundle(GRec.Words, Start);
						if (Found->Bundle)
						{
							++GNumBundles;
							FSubmitStats::Add(EStat::BundlesCreated);
							ForEachHandleWord(GRec.Words, Start, [&](int32 WordIndex)
							{
								GUsers.FindOrAdd(AsHandle<const void*>(GRec.Words[WordIndex])).AddUnique(Key);
							});
						}
					}
					Found->LastSeen = GFrame;
					if (Found->Bundle)
					{
						wgpuRenderPassEncoderExecuteBundles(S.Pass, 1, &Found->Bundle);
						bHit = true;
						ResetPassBindingState();   // executeBundles leaves nothing bound
						FSubmitStats::Add(EStat::BundleExecutes);
						FSubmitStats::Add(EStat::BundleDraws, uint64(Draws));
						return;
					}
				}
				else
				{
					if (Found)
					{
						DropEntry(Key);   // a hash collision: the newer segment takes the key
					}
					FBundle& Sighting = GBundles.Add(Key);
					Sighting.Words = GRec.Words;
					Sighting.LastSeen = GFrame;
					Sighting.Draws = Draws;
				}
			}
			FSubmitStats::Add(EStat::BundleDirectDraws, uint64(Draws));
			Replay(GRec.Words, PreambleEnd, FPassTarget{ S.Pass });   // the preamble is bound already
		}

		/** After a recorded draw: the draw boundary, and a content-defined cut when the draw's words hash to one */
		void EndRecordedDraw()
		{
			const int32 DrawStart = GRec.DrawEnd;
			GRec.bInDraw = false;
			++GRec.Draws;
			GRec.DrawEnd = GRec.Words.Num();
			const int32 Chunk = CVarRenderBundleChunkDraws.GetValueOnAnyThread();
			if (Chunk > 0 && GRec.Draws >= FMath::Max(1, CVarRenderBundleMinDraws.GetValueOnAnyThread()))
			{
				const uint64 Hash = CityHash64(reinterpret_cast<const char*>(GRec.Words.GetData() + DrawStart), (GRec.DrawEnd - DrawStart) * sizeof(uint64));
				if (Hash % uint64(Chunk) == 0)
				{
					Flush();
				}
			}
		}

		bool SegmentUses(const void* Pointer)
		{
			bool bUses = false;
			if (GRec.Words.Num())
			{
				const uint64 Word = Handle(Pointer);
				ForEachHandleWord(GRec.Words, int32(GRec.Words[0] & 0xff), [&](int32 WordIndex) { bUses |= GRec.Words[WordIndex] == Word; });
			}
			return bUses;
		}
	}

	namespace
	{
		/** -WebGPURenderBundles=0|1 (honoured in Shipping too), which wins over r.WebGPU.RenderBundles; -1 when not given */
		int32 RenderBundlesCommandLine()
		{
			static const int32 Override = []()
			{
				int32 Value = 0;
				return FParse::Value(FCommandLine::Get(), TEXT("WebGPURenderBundles="), Value) ? (Value != 0 ? 1 : 0) : -1;
			}();
			return Override;
		}
	}

	bool RenderBundlesEnabled()
	{
		const int32 Value = CVarRenderBundles.GetValueOnAnyThread();
		const int32 CommandLine = RenderBundlesCommandLine();
		const bool bWebKit = GWebGPU.WebKitMajor >= 0;   // the RHI's WebKit detector (WebGPUDevice.cpp)
		// The default (-1) is off on WebKit: there render bundles still corrupt the frame (black floor, black geometry,
		// missing shadows) even with vertex-only pipelines given an empty fragment stage, while r.WebGPU.RenderBundles=0
		// renders correctly (UE-411296). Chromium keeps them (+11% on mobile forward).
		// WasmForge: On Chinese domestic GPUs, enable RenderBundles on all tiers (including SM5) to reduce per-draw
		// CPU/driver submission overhead; ReadOnlyPasses safety probing remains active automatically.
		const bool bDomesticBundles = GWebGPU.DomesticProfile != FWebGPUDeviceState::EDomesticGPUProfile::None && !bWebKit;
		const bool bEnabled = CommandLine >= 0
			? CommandLine > 0
			: Value > 0 || (Value < 0 && ((GMaxRHIFeatureLevel < ERHIFeatureLevel::SM5 && !bWebKit) || bDomesticBundles));
		static const bool bLogged = [&]()
		{
			UE_LOGF(LogWebGPU, Display, "WebGPU render bundles: %ls (r.WebGPU.RenderBundles %d, -WebGPURenderBundles %d, WebKit %d)",
				bEnabled ? TEXT("on") : TEXT("off"), Value, CommandLine, GWebGPU.WebKitMajor);
			return true;
		}();
		(void)bLogged;
		return bEnabled;
	}

	void BundlePassBegan(bool bEligible, bool bDepthReadOnly, bool bStencilReadOnly, const FString& PassName)
	{
		FExecState& S = Exec();
		if (FSubmitStats::Enabled())
		{
			GPassName = FString::Printf(TEXT("%s#%d"), *PassName, GPassNameCounts.FindOrAdd(PassName)++);
			GPassSegment = 0;
		}
		GRec.Words.Reset();
		GRec.Draws = 0;
		GRec.DrawEnd = 0;
		GRec.bCacheable = true;
		GRec.bInDraw = false;
		GRec.bStencilKnown = false;
		GRec.bBlendKnown = false;
		// The aspects the pass attaches read-only, as its bundles' descriptors carry them (RecordBundle). The RHI marks stencil
		// read-only only for formats that have it, so a depth-only target is decided by its depth alone
		const bool bDepthRO = S.DepthFormat != WGPUTextureFormat_Undefined && bDepthReadOnly;
		const bool bStencilRO = S.DepthFormat != WGPUTextureFormat_Undefined && bStencilReadOnly;
		const bool bRecordable = bEligible && S.Pass && S.ColorFormats.Num() <= 8;
		if (bRecordable)
		{
			StartReadOnlyCheckIfNeeded();   // starts this device's check when it is due
		}
		// Where the device takes every bundle as writing depth and stencil, a bundle executed in a pass with a read-only aspect
		// fails validation and its whole submission is rejected: such a pass encodes its draws directly (ReadOnlyPassesRecord)
		GRec.bPass = bRecordable && (!(bDepthRO || bStencilRO) || ReadOnlyPassesRecord());
		if (!GRec.bPass)
		{
			return;
		}
		GRec.ColorFormats = S.ColorFormats;
		GRec.DepthFormat = S.DepthFormat;
		GRec.SampleCount = FMath::Max(S.SampleCount, 1u);
		GRec.bDepthReadOnly = bDepthRO;
		GRec.bStencilReadOnly = bStencilRO;
		GRec.Layout.Reset();
		const uint64 LayoutWords = 2 + uint64(GRec.ColorFormats.Num());
		GRec.Layout.Add(LayoutWords | (uint64(GRec.ColorFormats.Num()) << 8) | (uint64(GRec.SampleCount) << 16)
			| (uint64(GRec.bDepthReadOnly) << 32) | (uint64(GRec.bStencilReadOnly) << 33));
		GRec.Layout.Add(uint64(GRec.DepthFormat));
		for (WGPUTextureFormat Format : GRec.ColorFormats) { GRec.Layout.Add(uint64(Format)); }
	}

	void BundlePassEnding()
	{
		if (GRec.bPass)
		{
			Flush();
		}
		GRec.bPass = false;
	}

	void BundleBreak()
	{
		if (GRec.bPass)
		{
			Flush();
		}
	}

	bool BundlePassRecording()
	{
		return GRec.bPass;
	}

	void BundleDrawBegin()
	{
		if (!GRec.bPass)
		{
			return;
		}
		GRec.bInDraw = false;   // a draw that PrepareDraw dropped before recording anything ended there
		FExecState& S = Exec();
		if (!GRec.bStencilKnown || GRec.Stencil != S.StencilRef)
		{
			Flush();
			wgpuRenderPassEncoderSetStencilReference(S.Pass, S.StencilRef);
			GRec.bStencilKnown = true;
			GRec.Stencil = S.StencilRef;
		}
		if (!GRec.bBlendKnown || !(GRec.Blend == S.BlendFactor))
		{
			Flush();
			const WGPUColor Constant = { S.BlendFactor.R, S.BlendFactor.G, S.BlendFactor.B, S.BlendFactor.A };
			wgpuRenderPassEncoderSetBlendConstant(S.Pass, &Constant);
			GRec.bBlendKnown = true;
			GRec.Blend = S.BlendFactor;
		}
		GRec.bInDraw = true;   // until the draw is recorded
	}

	FBundleDirectScope::FBundleDirectScope()
	{
		BundleBreak();
		GRec.bDirect = true;
	}

	FBundleDirectScope::~FBundleDirectScope()
	{
		GRec.bDirect = false;
	}

	void PassSetPipeline(WGPURenderPipeline Pipeline)
	{
		if (!Recording())
		{
			wgpuRenderPassEncoderSetPipeline(Exec().Pass, Pipeline);
			return;
		}
		// a content-defined cut: a new pipeline after enough draws starts a segment. Nothing of this draw is recorded yet and
		// it sets the pipeline next, so a bundle may end here (it clears the binding state, which this draw then sets in full)
		if (CVarRenderBundleChunkDraws.GetValueOnAnyThread() > 0 && GRec.Words.Num() == GRec.DrawEnd
			&& GRec.Draws >= FMath::Max(1, CVarRenderBundleMinDraws.GetValueOnAnyThread()))
		{
			Flush(true);
		}
		BeginSegmentWords();
		AddPipeline(Pipeline);
	}

	void PassSetBindGroup(uint32 GroupIndex, WGPUBindGroup BindGroup, size_t OffsetCount, const uint32* Offsets, bool bCacheable)
	{
		if (!Recording())
		{
			wgpuRenderPassEncoderSetBindGroup(Exec().Pass, GroupIndex, BindGroup, OffsetCount, Offsets);
			return;
		}
		BeginSegmentWords();
		AddBindGroup(GroupIndex, BindGroup, OffsetCount, Offsets, bCacheable);
	}

	void PassSetVertexBuffer(uint32 Slot, WGPUBuffer Buffer, uint64 Offset, uint64 Size)
	{
		if (!Recording())
		{
			wgpuRenderPassEncoderSetVertexBuffer(Exec().Pass, Slot, Buffer, Offset, Size);
			return;
		}
		BeginSegmentWords();
		AddBuffer(OpVertex, Slot, Buffer, Offset, Size);
	}

	void PassSetIndexBuffer(WGPUBuffer Buffer, WGPUIndexFormat Format, uint64 Offset, uint64 Size)
	{
		if (!Recording())
		{
			wgpuRenderPassEncoderSetIndexBuffer(Exec().Pass, Buffer, Format, Offset, Size);
			return;
		}
		BeginSegmentWords();
		AddBuffer(OpIndex, uint32(Format), Buffer, Offset, Size);
	}

	void PassDraw(uint32 VertexCount, uint32 InstanceCount, uint32 FirstVertex, uint32 FirstInstance)
	{
		if (!Recording())
		{
			wgpuRenderPassEncoderDraw(Exec().Pass, VertexCount, InstanceCount, FirstVertex, FirstInstance);
			return;
		}
		BeginSegmentWords();
		GRec.Words.Add(OpDraw);
		GRec.Words.Add(uint64(VertexCount) | (uint64(InstanceCount) << 32));
		GRec.Words.Add(uint64(FirstVertex) | (uint64(FirstInstance) << 32));
		EndRecordedDraw();
	}

	void PassDrawIndexed(uint32 IndexCount, uint32 InstanceCount, uint32 FirstIndex, int32 BaseVertex, uint32 FirstInstance)
	{
		if (!Recording())
		{
			wgpuRenderPassEncoderDrawIndexed(Exec().Pass, IndexCount, InstanceCount, FirstIndex, BaseVertex, FirstInstance);
			return;
		}
		BeginSegmentWords();
		GRec.Words.Add(OpDrawIndexed);
		GRec.Words.Add(uint64(IndexCount) | (uint64(InstanceCount) << 32));
		GRec.Words.Add(uint64(FirstIndex) | (uint64(uint32(BaseVertex)) << 32));
		GRec.Words.Add(uint64(FirstInstance));
		EndRecordedDraw();
	}

	void ForgetBundlesUsing(const void* Released)
	{
		if (!Released)
		{
			return;
		}
		if (SegmentUses(Released))
		{
			Flush();   // the open segment encodes before the handle goes
		}
		TArray<uint64> Keys;
		if (!GUsers.RemoveAndCopyValue(Released, Keys))
		{
			return;
		}
		for (uint64 Key : Keys)
		{
			DropEntry(Key);
		}
	}

	void BundlesAfterSubmit()
	{
		for (WGPURenderBundle Bundle : GRetired)
		{
			wgpuRenderBundleRelease(Bundle);
		}
		GRetired.Reset();
	}

	void BundlesFrameEnd()
	{
		++GFrame;
		GPassNameCounts.Reset();
		ReportDiag();
		if (GBundles.Num() == 0 || GFrame - GLastEviction < 4)
		{
			return;
		}
		GLastEviction = GFrame;
		TArray<uint64, TInlineAllocator<64>> Old;
		for (const TPair<uint64, FBundle>& Pair : GBundles)
		{
			const uint32 Age = GFrame - Pair.Value.LastSeen;
			if (Age > (Pair.Value.Bundle ? BundleMaxAgeFrames : RepeatFrames() + 1))
			{
				Old.Add(Pair.Key);
			}
		}
		for (uint64 Key : Old)
		{
			DropEntry(Key);
		}
	}

	// The RHI's console-line helper (WebGPURenderBundles.h)
	void PrintConsoleLine(const FString& Line)
	{
#if PLATFORM_WASM
		// Printed directly only where no console route prints the log line: without engine stdio nothing echoes it, and
		// UE_LOG_ACTIVE (the log macro's own gate: compiled-in minimum, the category's compile-time and current levels; 0
		// without logging) is false where it is not logged. Read per call
#if UE_ALLOW_ENGINE_STDIO_OUTPUT
		if (!UE_LOG_ACTIVE(LogWebGPU, Display))
#endif
		{
			FPlatformMisc::LocalPrint(*(TEXT("LogWebGPU: Display: ") + Line));
		}
#endif
		UE_LOGF(LogWebGPU, Display, "%ls", *Line);
	}
}
