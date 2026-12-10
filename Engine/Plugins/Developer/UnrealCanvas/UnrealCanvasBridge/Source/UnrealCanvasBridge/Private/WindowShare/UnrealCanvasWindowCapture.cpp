// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WindowShare/UnrealCanvasWindowCapture.h"

#include "CommonRenderResources.h"
#include "Containers/Map.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "GlobalShader.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Hash/xxhash.h"
#include "Misc/ScopeLock.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHICommandList.h"
#include "RHIGPUReadback.h"
#include "RHIStaticStates.h"
#include "RHISurfaceDataConversion.h"
#include "Rendering/SlateRenderer.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderTargetPool.h"
#include "RenderingThread.h"
#include "ScreenPass.h"
#include "Slate/SlateViewportProvider.h"
#include "SystemTextures.h"
#include "Tasks/Task.h"
#include "Templates/UniquePtr.h"
#include "UnrealCanvasSharedTextureOutput.h"
#include "WindowShare/UnrealCanvasWindowStreamer.h"

#include <atomic>

namespace UE::UnrealCanvasBridge::WindowShare
{
	/** Copies of one window in flight at once: enough for the readback to lag the GPU by two frames. */
	static constexpr int32 SlotsPerWindow = 3;

	/** What ConvertRAWSurfaceDataToFColor reads; a back buffer is 8-bit BGRA, or 10-bit when HDR asks for it. */
	static bool IsConvertible(const EPixelFormat Format)
	{
		switch (Format)
		{
		case PF_B8G8R8A8:
		case PF_R8G8B8A8:
		case PF_A2B10G10R10:
		case PF_FloatRGBA:
			return true;
		default:
			return false;
		}
	}

	/** What the GPU composite blends into its 8-bit picture: display-encoded values, as the CPU composite reads them.
	 *  The editor's back buffers are 10-bit by default (r.DefaultBackBufferPixelFormat), the same encoding at more bits.
	 *  A float back buffer holds linear HDR values, which the shared texture's sRGB label would misdescribe. */
	static bool IsGpuCompositable(const EPixelFormat Format)
	{
		switch (Format)
		{
		case PF_B8G8R8A8:
		case PF_R8G8B8A8:
		case PF_A2B10G10R10:
			return true;
		default:
			return false;
		}
	}

	struct FPixels
	{
		TArray<FColor> Pixels;
		FIntPoint Size = FIntPoint::ZeroValue;
		/** When the copy they came from was queued. */
		double CopyTime = 0.0;
		/** The plan of the tick that copy was made in (FSlot::Plan): where the windows were. */
		FUnrealCanvasWindowCapture::FPlan Plan;
		/** Whether that copy composites its share's frame (FSlot::bComposites). */
		bool bComposites = false;
	};

	static bool IsSameLayers(TConstArrayView<FUnrealCanvasWindowCapture::FLayer> A, TConstArrayView<FUnrealCanvasWindowCapture::FLayer> B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (A[Index].Serial != B[Index].Serial || A[Index].Offset != B[Index].Offset || A[Index].Opacity != B[Index].Opacity)
			{
				return false;
			}
		}
		return true;
	}

	/** Draws InputRect of Input into OutputRect of Output, texel for texel, through BlendState with BlendFactor as the
	 *  RHI's constant blend factor. */
	static void AddLayerDrawPass(FRDGBuilder& GraphBuilder, FRDGTextureRef Input, const FIntRect& InputRect, FRDGTextureRef Output,
		const FIntRect& OutputRect, FRHIBlendState* BlendState, const FLinearColor& BlendFactor, ERenderTargetLoadAction LoadAction)
	{
		const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);
		TShaderMapRef<FScreenPassVS> VertexShader(ShaderMap);
		TShaderMapRef<FCopyRectPS> PixelShader(ShaderMap);
		FCopyRectPS::FParameters* Parameters = GraphBuilder.AllocParameters<FCopyRectPS::FParameters>();
		Parameters->InputTexture = Input;
		Parameters->InputSampler = TStaticSamplerState<SF_Point>::GetRHI();
		Parameters->RenderTargets[0] = FRenderTargetBinding(Output, LoadAction);

		const FScreenPassViewInfo ViewInfo;
		const FScreenPassTextureViewport InputViewport(Input->Desc.Extent, InputRect);
		const FScreenPassTextureViewport OutputViewport(Output->Desc.Extent, OutputRect);
		const FScreenPassPipelineState PipelineState(VertexShader, PixelShader, BlendState);
		GraphBuilder.AddPass(RDG_EVENT_NAME("UnrealCanvasWindowShareLayer"), Parameters, ERDGPassFlags::Raster,
			[ViewInfo, InputViewport, OutputViewport, PipelineState, PixelShader, Parameters, BlendFactor](FRDGAsyncTask, FRHICommandList& RHICmdList)
			{
				DrawScreenPass(RHICmdList, ViewInfo, OutputViewport, InputViewport, PipelineState, EScreenPassDrawFlags::None,
					[PixelShader, Parameters, BlendFactor](FRHICommandList& SetupCmdList)
					{
						SetupCmdList.SetBlendFactor(BlendFactor);
						SetShaderParameters(SetupCmdList, PixelShader, PixelShader.GetPixelShader(), *Parameters);
					});
			});
	}
}

struct FUnrealCanvasWindowCapture::FShared : public TSharedFromThis<FUnrealCanvasWindowCapture::FShared, ESPMode::ThreadSafe>
{
	struct FSlot
	{
		TUniquePtr<FRHIGPUTextureReadback> Readback;
		EPixelFormat Format = PF_Unknown;
		FIntPoint Size = FIntPoint::ZeroValue;
		/** From the copy until the worker is done with the mapped copy. */
		bool bInUse = false;
		/** Copied and not yet mapped. */
		bool bCopyPending = false;
		double CopyTime = 0.0;
		/** The plan of the tick the copy was made in, without its SharedOutput. */
		FPlan Plan;
		/** Whether the copy composites its share's frame by that plan once converted: every host copy, and a popup's while
		 *  its host is not being drawn. */
		bool bComposites = false;
	};

	struct FRing
	{
		FSlot Slots[UE::UnrealCanvasBridge::WindowShare::SlotsPerWindow];

		bool IsInUse() const
		{
			for (const FSlot& Slot : Slots)
			{
				if (Slot.bInUse)
				{
					return true;
				}
			}
			return false;
		}
	};

	/** A window's latest picture on the GPU, for the GPU composite. Kept while it is not drawn, as LatestPixels is. */
	struct FGpuLayer
	{
		TRefCountPtr<IPooledRenderTarget> Texture;
		/** Which copy filled it, from NextGpuCopySerial. */
		uint64 CopySerial = 0;
	};

	/** What a share's last GPU composite was drawn from. */
	struct FGpuShare
	{
		uint64 CompositedSerial = 0;
		TArray<FLayer> Layers;
	};

	struct FPendingGpuShot
	{
		uint32 ShareId = 0;
		FString Path;
		/** Null until a composite is copied into it. */
		TUniquePtr<FRHIGPUTextureReadback> Readback;
		FIntPoint Size = FIntPoint::ZeroValue;
	};

	// Render thread only. Windows go by their layer's serial (FLayer::Serial).
	TArray<FPlan> Plans;
	TMap<uint64, TUniquePtr<FRing>> Rings;
	/** When each share's host was last drawn. Slate draws only the modal (and tooltips, notifications) while one is
	 *  up, so a host can stop being drawn while the windows over it still change. */
	TMap<uint32, double> LastHostDrawTime;
	TMap<uint64, FGpuLayer> GpuLayers;
	TMap<uint32, FGpuShare> GpuShares;
	uint64 NextGpuCopySerial = 0;
	TArray<FPendingGpuShot> PendingGpuShots;

	FCriticalSection GpuShotsLock;
	TArray<FGpuShot> FinishedGpuShots;

	mutable FCriticalSection GpuUnsupportedLock;
	TSet<uint32> GpuUnsupportedShares;

	std::atomic<uint64> GpuCopies{0};
	std::atomic<uint64> GpuComposites{0};
	std::atomic<uint64> GpuPublishes{0};

	// Every planned window's latest pixels, by serial, written and read by worker tasks. A conversion that lands after
	// its window left the plans adds pixels no plan names, which the next plan drops.
	FCriticalSection PixelsLock;
	TMap<uint64, TSharedPtr<UE::UnrealCanvasBridge::WindowShare::FPixels, ESPMode::ThreadSafe>> LatestPixels;
	/** What the last composite with more than the host did with each layer, for the log. Under PixelsLock. */
	FString LastLayerReport;

	/** One share's composites. One worker at a time composites a share's frames and takes the newest plan asked for
	 *  meanwhile next, so the frames go out in plan order with every window's pixels no older than in the frame before,
	 *  and no worker waits for another. */
	struct FCompositeOrder
	{
		/** The plan of the last frame composited. */
		uint64 PlanSeq = 0;
		/** Whether a worker is compositing the share's frames. */
		bool bRunning = false;
		/** The newest plan asked for while that worker ran, and the copy time it came with. */
		TOptional<FPlan> Pending;
		double PendingCopyTime = 0.0;
	};
	/** By share, under PixelsLock; dropped once the share has left the plans and no worker composites it. */
	TMap<uint32, FCompositeOrder> CompositeOrders;

	// Set on the game thread before the renderer is listened to, read by worker tasks.
	FOnFrame OnFrame;

	// Render thread: after Stop, a slot's readback is released as soon as nothing reads it.
	bool bStopped = false;

	/** Copies queued and not yet mapped, and whether a poll is queued on the render thread. */
	std::atomic<int32> PendingCopies{0};
	std::atomic<bool> bPollQueued{false};

	std::atomic<uint64> Copies{0};
	std::atomic<uint64> CopyMicros{0};
	std::atomic<uint64> Conversions{0};
	std::atomic<uint64> ConvertMicros{0};
	std::atomic<uint64> Composites{0};
	std::atomic<uint64> CompositeMicros{0};
	std::atomic<uint64> Skipped{0};

	static uint64 MicrosSince(double Start)
	{
		return static_cast<uint64>((FPlatformTime::Seconds() - Start) * 1.0e6);
	}

	void OnBackBufferReady(SWindow& Window, ISlateViewportProvider& ViewportProvider);
	void PollReadbacks();

	/** Submits queued GPU work when a copy has waited longer than a frame takes to finish. A Slate modal loop draws
	 *  windows but never ends an engine frame, and offscreen nothing presents, so the copies would wait until the
	 *  modal closes. */
	void SubmitIfStalled();
	std::atomic<uint64> StallSubmits{0};
	void SetPlans_RenderThread(TArray<FPlan>&& InPlans);
	/** Composites the plan's windows from their latest pixels, or leaves it to the worker compositing the share. */
	void Composite(const FPlan& Plan, double CopyTime);
	/** Composites one frame and hands it to OnFrame; nothing until the host has pixels, or once a newer plan's is out. */
	void CompositeFrame(const FPlan& Plan, double CopyTime);

	void CompositeGpu_RenderThread(FRHICommandListImmediate& RHICmdList);
	/** Draws the plan's layer textures into a new texture the host's size, the host opaque and each popup over it with
	 *  the CPU composite's straight-alpha blend. */
	FRDGTextureRef AddGpuComposite(FRDGBuilder& GraphBuilder, const FPlan& Plan, const FGpuLayer& Host) const;
	void PollGpuShots();
};

void FUnrealCanvasWindowCapture::FShared::SetPlans_RenderThread(TArray<FPlan>&& InPlans)
{
	Plans = MoveTemp(InPlans);

	TSet<uint64> Planned;
	TSet<uint64> GpuPlanned;
	TSet<uint32> GpuPlannedShares;
	for (const FPlan& Plan : Plans)
	{
		for (const FLayer& Layer : Plan.Layers)
		{
			Planned.Add(Layer.Serial);
			if (Plan.bGpuComposite)
			{
				GpuPlanned.Add(Layer.Serial);
			}
		}
		if (Plan.bGpuComposite)
		{
			GpuPlannedShares.Add(Plan.ShareId);
		}
	}
	for (auto It = Rings.CreateIterator(); It; ++It)
	{
		if (!Planned.Contains(It.Key()) && !It.Value()->IsInUse())
		{
			It.RemoveCurrent();
		}
	}
	// Up to 16 MB a window: they go as soon as no share wants the GPU path.
	for (auto It = GpuLayers.CreateIterator(); It; ++It)
	{
		if (!GpuPlanned.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = GpuShares.CreateIterator(); It; ++It)
	{
		if (!GpuPlannedShares.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	auto IsPlanned = [this](uint32 ShareId)
	{
		return Plans.ContainsByPredicate([ShareId](const FPlan& Plan) { return Plan.ShareId == ShareId; });
	};
	PendingGpuShots.RemoveAll([&IsPlanned](const FPendingGpuShot& Shot)
	{
		return !Shot.Readback.IsValid() && !IsPlanned(Shot.ShareId);
	});
	{
		FScopeLock UnsupportedLock(&GpuUnsupportedLock);
		for (auto It = GpuUnsupportedShares.CreateIterator(); It; ++It)
		{
			if (!IsPlanned(*It))
			{
				It.RemoveCurrent();
			}
		}
	}
	FScopeLock Lock(&PixelsLock);
	for (auto It = LastHostDrawTime.CreateIterator(); It; ++It)
	{
		if (!IsPlanned(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = CompositeOrders.CreateIterator(); It; ++It)
	{
		// Kept while a worker composites the share, so that one back in the plans by then keeps its order.
		if (!IsPlanned(It.Key()) && !It.Value().bRunning)
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = LatestPixels.CreateIterator(); It; ++It)
	{
		if (!Planned.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
}

void FUnrealCanvasWindowCapture::FShared::OnBackBufferReady(SWindow& Window, ISlateViewportProvider& ViewportProvider)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::WindowShareCopy);
	using namespace UE::UnrealCanvasBridge::WindowShare;
	check(IsInRenderingThread());
	const double Start = FPlatformTime::Seconds();

	PollReadbacks();

	const FPlan* OwningPlan = nullptr;
	uint64 Serial = 0;
	bool bIsHost = false;
	for (const FPlan& Plan : Plans)
	{
		if (!Plan.bActive)
		{
			continue;
		}
		for (int32 Index = 0; Index < Plan.Layers.Num(); ++Index)
		{
			if (Plan.Layers[Index].Window == &Window)
			{
				OwningPlan = &Plan;
				Serial = Plan.Layers[Index].Serial;
				bIsHost = Index == 0;
			}
		}
	}
	if (!OwningPlan)
	{
		return;
	}

	// Fetched every frame, never kept: the renderer makes a new texture whenever the window is resized.
	FRHITexture* BackBuffer = ViewportProvider.GetBackBufferResource();
	if (!BackBuffer)
	{
		return;
	}
	const FIntPoint Size = BackBuffer->GetSizeXY();
	const EPixelFormat Format = BackBuffer->GetFormat();
	if (Size.X <= 0 || Size.Y <= 0)
	{
		return;
	}

	static constexpr double HostStaleSeconds = 0.1;
	const double* LastHostDraw = LastHostDrawTime.Find(OwningPlan->ShareId);
	const bool bHostStale = !LastHostDraw || Start - *LastHostDraw > HostStaleSeconds;
	if (bIsHost)
	{
		LastHostDrawTime.Add(OwningPlan->ShareId, Start);
	}
	// A host copy composites its share's frame, and so does a popup's while its host is not being drawn, but only on a
	// tick the plan reads the host back for.
	const bool bComposites = bIsHost || (OwningPlan->bReadback && bHostStale);

	const bool bGpuCopy = OwningPlan->bGpuComposite && IsGpuCompositable(Format);
	if (OwningPlan->bGpuComposite && !bGpuCopy)
	{
		FScopeLock UnsupportedLock(&GpuUnsupportedLock);
		GpuUnsupportedShares.Add(OwningPlan->ShareId);
	}

	FSlot* Free = nullptr;
	if (IsConvertible(Format) && (!bIsHost || OwningPlan->bReadback))
	{
		TUniquePtr<FRing>& Ring = Rings.FindOrAdd(Serial);
		if (!Ring.IsValid())
		{
			Ring = MakeUnique<FRing>();
		}
		for (FSlot& Slot : Ring->Slots)
		{
			if (!Slot.bInUse)
			{
				Free = &Slot;
				break;
			}
		}
		if (!Free)
		{
			// Every copy of this window is still on its way back: this frame is skipped.
			Skipped.fetch_add(1, std::memory_order_relaxed);
		}
		else if (!Free->Readback.IsValid() || Free->Format != Format || Free->Size != Size)
		{
			Free->Readback = MakeUnique<FRHIGPUTextureReadback>(TEXT("UnrealCanvasWindowShare"));
			Free->Format = Format;
			Free->Size = Size;
		}
	}
	if (!Free && !bGpuCopy)
	{
		return;
	}

	{
		// Slate's own graph leaves the back buffer in Present; it goes back to that after the copy.
		FRDGBuilder GraphBuilder(FRHICommandListImmediate::Get(), RDG_EVENT_NAME("UnrealCanvasWindowShareCopy"));
		FRDGTextureRef Source = RegisterExternalTexture(GraphBuilder, BackBuffer, TEXT("UnrealCanvasWindowShareSource"));
		if (bGpuCopy)
		{
			FGpuLayer& Layer = GpuLayers.FindOrAdd(Serial);
			if (!Layer.Texture.IsValid() || Layer.Texture->GetDesc().Extent != Size || Layer.Texture->GetDesc().Format != Format)
			{
				Layer.Texture = AllocatePooledTexture(FRDGTextureDesc::Create2D(Size, Format, FClearValueBinding::None, TexCreate_ShaderResource),
					TEXT("UnrealCanvasWindowShareLayer"));
			}
			AddCopyTexturePass(GraphBuilder, Source, GraphBuilder.RegisterExternalTexture(Layer.Texture));
			Layer.CopySerial = ++NextGpuCopySerial;
			GpuCopies.fetch_add(1, std::memory_order_relaxed);
		}
		if (Free)
		{
			AddEnqueueCopyPass(GraphBuilder, Free->Readback.Get(), Source);
		}
		GraphBuilder.SetTextureAccessFinal(Source, ERHIAccess::Present);
		GraphBuilder.Execute();
	}
	if (!Free)
	{
		return;
	}

	Free->bInUse = true;
	Free->bCopyPending = true;
	PendingCopies.fetch_add(1, std::memory_order_relaxed);
	Free->CopyTime = FPlatformTime::Seconds();
	Free->Plan = *OwningPlan;
	// The worker composite has no use for it, and the output's capture objects must be let go on the game thread.
	Free->Plan.SharedOutput.Reset();
	Free->bComposites = bComposites;
	Copies.fetch_add(1, std::memory_order_relaxed);
	CopyMicros.fetch_add(MicrosSince(Start), std::memory_order_relaxed);
}

void FUnrealCanvasWindowCapture::FShared::SubmitIfStalled()
{
	static constexpr double StalledSeconds = 0.01;
	const double Now = FPlatformTime::Seconds();
	for (const TPair<uint64, TUniquePtr<FRing>>& Entry : Rings)
	{
		for (const FSlot& Slot : Entry.Value->Slots)
		{
			if (Slot.bCopyPending && Now - Slot.CopyTime > StalledSeconds)
			{
				FRHICommandListImmediate::Get().ImmediateFlush(EImmediateFlushType::DispatchToRHIThread, ERHISubmitFlags::SubmitToGPU);
				StallSubmits.fetch_add(1, std::memory_order_relaxed);
				return;
			}
		}
	}
}

void FUnrealCanvasWindowCapture::FShared::PollReadbacks()
{
	using namespace UE::UnrealCanvasBridge::WindowShare;

	for (TPair<uint64, TUniquePtr<FRing>>& Entry : Rings)
	{
		const uint64 Serial = Entry.Key;
		for (FSlot& Slot : Entry.Value->Slots)
		{
			if (!Slot.bCopyPending || !Slot.Readback->IsReady())
			{
				continue;
			}
			Slot.bCopyPending = false;
			PendingCopies.fetch_sub(1, std::memory_order_relaxed);
			int32 RowPitchPixels = 0;
			const uint8* Mapped = static_cast<const uint8*>(Slot.Readback->Lock(RowPitchPixels));
			if (!Mapped || RowPitchPixels < Slot.Size.X)
			{
				Slot.Readback->Unlock();
				Slot.bInUse = false;
				continue;
			}

			// The worker reads the mapped copy in place; it is unlocked on the render thread once the worker is done,
			// before the slot is free for the next copy.
			const uint32 PitchBytes = static_cast<uint32>(RowPitchPixels) * GPixelFormats[Slot.Format].BlockBytes;
			FSlot* SlotPtr = &Slot;
			UE::Tasks::Launch(TEXT("UnrealCanvasWindowShareConvert"),
				[Shared = AsShared(), SlotPtr, Serial, Mapped, PitchBytes, Format = Slot.Format, Size = Slot.Size,
					CopyTime = Slot.CopyTime, Plan = Slot.Plan, bComposites = Slot.bComposites]()
				{
					TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::WindowShareConvert);
					const double ConvertStart = FPlatformTime::Seconds();
					TSharedRef<FPixels, ESPMode::ThreadSafe> Pixels = MakeShared<FPixels, ESPMode::ThreadSafe>();
					Pixels->Size = Size;
					Pixels->CopyTime = CopyTime;
					Pixels->Plan = Plan;
					Pixels->bComposites = bComposites;
					Pixels->Pixels.SetNumUninitialized(Size.X * Size.Y);
					const bool bConverted = ConvertRAWSurfaceDataToFColor(Format, Size.X, Size.Y, const_cast<uint8*>(Mapped), PitchBytes,
						Pixels->Pixels.GetData(), FReadSurfaceDataFlags());

					Shared->Conversions.fetch_add(1, std::memory_order_relaxed);
					Shared->ConvertMicros.fetch_add(MicrosSince(ConvertStart), std::memory_order_relaxed);

					ENQUEUE_RENDER_COMMAND(UnrealCanvasWindowShareUnlock)([Shared, SlotPtr](FRHICommandListImmediate&)
					{
						SlotPtr->Readback->Unlock();
						SlotPtr->bInUse = false;
						if (Shared->bStopped)
						{
							SlotPtr->Readback.Reset();
						}
					});

					if (!bConverted)
					{
						return;
					}
					// The copy whose plan and copy time this conversion composites by, if it composites.
					TSharedPtr<const FPixels, ESPMode::ThreadSafe> CompositeBy;
					{
						// Conversions finish out of order: an older copy does not take the place of a newer one.
						FScopeLock Lock(&Shared->PixelsLock);
						TSharedPtr<FPixels, ESPMode::ThreadSafe>& Latest = Shared->LatestPixels.FindOrAdd(Serial);
						if (!Latest.IsValid() || Latest->CopyTime <= Pixels->CopyTime)
						{
							Latest = Pixels;
							if (bComposites)
							{
								CompositeBy = Pixels;
							}
						}
						else if (bComposites && !Latest->bComposites)
						{
							// The newer copy composites nothing (a popup's on a tick without a readback), so this composite
							// shows it rather than the next readback, by the plan of the tick it was copied in when that
							// plan is this share's (a popup can be over two shares' hosts).
							CompositeBy = Latest->Plan.ShareId == Pixels->Plan.ShareId ? TSharedPtr<const FPixels, ESPMode::ThreadSafe>(Latest)
								: TSharedPtr<const FPixels, ESPMode::ThreadSafe>(Pixels);
						}
					}
					if (CompositeBy.IsValid())
					{
						Shared->Composite(CompositeBy->Plan, CompositeBy->CopyTime);
					}
				});
		}
	}
}

void FUnrealCanvasWindowCapture::FShared::Composite(const FPlan& Plan, double CopyTime)
{
	{
		FScopeLock Lock(&PixelsLock);
		FCompositeOrder& Order = CompositeOrders.FindOrAdd(Plan.ShareId);
		if (Order.bRunning)
		{
			if (!Order.Pending.IsSet() || Order.Pending->Seq <= Plan.Seq)
			{
				Order.Pending = Plan;
				Order.PendingCopyTime = CopyTime;
			}
			return;
		}
		Order.bRunning = true;
	}
	CompositeFrame(Plan, CopyTime);
	for (;;)
	{
		TOptional<FPlan> Next;
		double NextCopyTime = 0.0;
		{
			FScopeLock Lock(&PixelsLock);
			FCompositeOrder& Order = CompositeOrders.FindChecked(Plan.ShareId);
			if (!Order.Pending.IsSet())
			{
				Order.bRunning = false;
				return;
			}
			Next = MoveTemp(Order.Pending);
			Order.Pending.Reset();
			NextCopyTime = Order.PendingCopyTime;
		}
		CompositeFrame(Next.GetValue(), NextCopyTime);
	}
}

void FUnrealCanvasWindowCapture::FShared::CompositeFrame(const FPlan& Plan, double CopyTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::WindowShareComposite);
	using namespace UE::UnrealCanvasBridge::WindowShare;

	TSharedPtr<FPixels, ESPMode::ThreadSafe> HostPixels;
	{
		FScopeLock Lock(&PixelsLock);
		FCompositeOrder& Order = CompositeOrders.FindChecked(Plan.ShareId);
		if (Plan.Seq < Order.PlanSeq)
		{
			// A newer plan's frame is out, with pixels as new as any this one would read.
			return;
		}
		HostPixels = LatestPixels.FindRef(Plan.Layers[0].Serial);
		if (!HostPixels.IsValid())
		{
			return;
		}
		Order.PlanSeq = Plan.Seq;
	}
	const double Start = FPlatformTime::Seconds();
	const FPixels& Host = *HostPixels;

	TSharedRef<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> Frame = MakeShared<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe>();
	Frame->ShareId = Plan.ShareId;
	Frame->PlanSeq = Plan.Seq;
	Frame->Width = Host.Size.X;
	Frame->Height = Host.Size.Y;
	Frame->AppliedSeq = Plan.AppliedSeq;
	Frame->AppliedTime = Plan.AppliedTime;
	Frame->CopyTime = CopyTime;
	Frame->Cursor = Plan.Cursor;
	Frame->Layers = 1;

	const int32 PixelCount = Host.Size.X * Host.Size.Y;
	Frame->Rgba.SetNumUninitialized(PixelCount * 4);
	uint8* Out = Frame->Rgba.GetData();
	for (int32 Index = 0; Index < PixelCount; ++Index)
	{
		const FColor& Color = Host.Pixels[Index];
		Out[Index * 4 + 0] = Color.R;
		Out[Index * 4 + 1] = Color.G;
		Out[Index * 4 + 2] = Color.B;
		Out[Index * 4 + 3] = 255;
	}

	FString LayerReport;
	for (int32 LayerIndex = 1; LayerIndex < Plan.Layers.Num(); ++LayerIndex)
	{
		const FLayer& Planned = Plan.Layers[LayerIndex];
		TSharedPtr<FPixels, ESPMode::ThreadSafe> Popup;
		{
			FScopeLock Lock(&PixelsLock);
			Popup = LatestPixels.FindRef(Planned.Serial);
		}
		if (!Popup.IsValid())
		{
			LayerReport += FString::Printf(TEXT(" [%d: no pixels]"), LayerIndex);
			continue;
		}
		// The plan says which popups show, but a popup's latest pixels can come from a newer or older tick than the plan.
		// They are placed where the popup was on that tick, or the frame would show it where it never was. That offset is
		// from the host of the share the copy was made for: a popup over two shares' hosts is placed by this plan in the
		// other share.
		const FLayer* Copied = Popup->Plan.ShareId != Plan.ShareId ? nullptr
			: Popup->Plan.Layers.FindByPredicate([&Planned](const FLayer& Candidate)
			{
				return Candidate.Serial == Planned.Serial;
			});
		const FLayer& Layer = Copied != nullptr ? *Copied : Planned;
		if (Layer.Opacity <= 0.0f)
		{
			LayerReport += FString::Printf(TEXT(" [%d: opacity 0]"), LayerIndex);
			continue;
		}
		{
			uint64 AlphaSum = 0;
			for (const FColor& Pixel : Popup->Pixels)
			{
				AlphaSum += Pixel.A;
			}
			LayerReport += FString::Printf(TEXT(" [%d: %dx%d at (%d,%d) opacity %.2f mean alpha %.1f]"), LayerIndex, Popup->Size.X, Popup->Size.Y,
				Layer.Offset.X, Layer.Offset.Y, Layer.Opacity, Popup->Pixels.Num() > 0 ? double(AlphaSum) / Popup->Pixels.Num() : 0.0);
		}
		++Frame->Layers;
		const int32 X0 = FMath::Max(0, Layer.Offset.X);
		const int32 Y0 = FMath::Max(0, Layer.Offset.Y);
		const int32 X1 = FMath::Min(Host.Size.X, Layer.Offset.X + Popup->Size.X);
		const int32 Y1 = FMath::Min(Host.Size.Y, Layer.Offset.Y + Popup->Size.Y);
		const float Opacity = FMath::Min(Layer.Opacity, 1.0f);
		for (int32 Y = Y0; Y < Y1; ++Y)
		{
			const FColor* SourceRow = Popup->Pixels.GetData() + (Y - Layer.Offset.Y) * Popup->Size.X - Layer.Offset.X;
			uint8* DestRow = Out + Y * Host.Size.X * 4;
			for (int32 X = X0; X < X1; ++X)
			{
				const FColor& Source = SourceRow[X];
				const float Alpha = (Source.A / 255.0f) * Opacity;
				uint8* Dest = DestRow + X * 4;
				if (Alpha >= 0.999f)
				{
					Dest[0] = Source.R;
					Dest[1] = Source.G;
					Dest[2] = Source.B;
				}
				else if (Alpha > 0.001f)
				{
					Dest[0] = static_cast<uint8>(Source.R * Alpha + Dest[0] * (1.0f - Alpha) + 0.5f);
					Dest[1] = static_cast<uint8>(Source.G * Alpha + Dest[1] * (1.0f - Alpha) + 0.5f);
					Dest[2] = static_cast<uint8>(Source.B * Alpha + Dest[2] * (1.0f - Alpha) + 0.5f);
				}
			}
		}
	}

	if (!LayerReport.IsEmpty())
	{
		FScopeLock Lock(&PixelsLock);
		LastLayerReport = FString::Printf(TEXT("share %u, %d layers:"), Plan.ShareId, Plan.Layers.Num()) + LayerReport;
	}
	Frame->Hash = FXxHash64::HashBuffer(Frame->Rgba.GetData(), Frame->Rgba.Num()).Hash;
	Frame->PublishTime = FPlatformTime::Seconds();
	Composites.fetch_add(1, std::memory_order_relaxed);
	CompositeMicros.fetch_add(MicrosSince(Start), std::memory_order_relaxed);
	if (OnFrame)
	{
		OnFrame(Frame);
	}
}

FRDGTextureRef FUnrealCanvasWindowCapture::FShared::AddGpuComposite(FRDGBuilder& GraphBuilder, const FPlan& Plan, const FGpuLayer& Host) const
{
	using namespace UE::UnrealCanvasBridge::WindowShare;

	FRDGTextureRef HostTexture = GraphBuilder.RegisterExternalTexture(Host.Texture);
	const FIntPoint HostSize = HostTexture->Desc.Extent;
	const FIntRect HostRect(FIntPoint::ZeroValue, HostSize);
	FRDGTextureRef Composite = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(HostSize, PF_B8G8R8A8, FClearValueBinding(FLinearColor::Black), TexCreate_RenderTargetable | TexCreate_ShaderResource),
		TEXT("UnrealCanvasWindowShareComposite"));

	// Opaque: receivers draw the picture blended, and the CPU composite forces the host's alpha to 255 too. Cleared to
	// alpha 1, then only the color is drawn.
	AddLayerDrawPass(GraphBuilder, HostTexture, HostRect, Composite, HostRect, TStaticBlendState<CW_RGB>::GetRHI(), FLinearColor::White,
		ERenderTargetLoadAction::EClear);

	// The CPU composite's straight alpha, Src * a + Dst * (1 - a) with a = Src.a * opacity, in the same display-encoded
	// values. No blend factor multiplies two values, so a is drawn into the composite's alpha first and the color blend
	// reads it from there; the alpha is made opaque again after each popup.
	FRHIBlendState* AlphaFromPopup = TStaticBlendState<CW_ALPHA, BO_Add, BF_One, BF_Zero, BO_Add, BF_ConstantBlendFactor, BF_Zero>::GetRHI();
	FRHIBlendState* ColorOverDest = TStaticBlendState<CW_RGB, BO_Add, BF_DestAlpha, BF_InverseDestAlpha>::GetRHI();
	FRHIBlendState* AlphaOnly = TStaticBlendState<CW_ALPHA>::GetRHI();
	FRDGTextureRef White = nullptr;
	for (int32 LayerIndex = 1; LayerIndex < Plan.Layers.Num(); ++LayerIndex)
	{
		const FLayer& Layer = Plan.Layers[LayerIndex];
		const float Opacity = FMath::Min(Layer.Opacity, 1.0f);
		const FGpuLayer* Popup = GpuLayers.Find(Layer.Serial);
		if (Opacity <= 0.0f || !Popup || !Popup->Texture.IsValid())
		{
			continue;
		}
		const FIntPoint PopupSize = Popup->Texture->GetDesc().Extent;
		FIntRect Dest(Layer.Offset, Layer.Offset + PopupSize);
		Dest.Clip(HostRect);
		if (Dest.IsEmpty())
		{
			continue;
		}
		const FIntRect Source(Dest.Min - Layer.Offset, Dest.Max - Layer.Offset);
		FRDGTextureRef PopupTexture = GraphBuilder.RegisterExternalTexture(Popup->Texture);
		AddLayerDrawPass(GraphBuilder, PopupTexture, Source, Composite, Dest, AlphaFromPopup, FLinearColor(Opacity, Opacity, Opacity, Opacity),
			ERenderTargetLoadAction::ELoad);
		AddLayerDrawPass(GraphBuilder, PopupTexture, Source, Composite, Dest, ColorOverDest, FLinearColor::White, ERenderTargetLoadAction::ELoad);
		if (!White)
		{
			White = GSystemTextures.GetWhiteDummy(GraphBuilder);
		}
		AddLayerDrawPass(GraphBuilder, White, FIntRect(0, 0, 1, 1), Composite, Dest, AlphaOnly, FLinearColor::White, ERenderTargetLoadAction::ELoad);
	}
	return Composite;
}

void FUnrealCanvasWindowCapture::FShared::CompositeGpu_RenderThread(FRHICommandListImmediate& RHICmdList)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::WindowShareGpuComposite);
	using namespace UE::UnrealCanvasBridge::WindowShare;
	check(IsInRenderingThread());

	PollGpuShots();
	for (const FPlan& Plan : Plans)
	{
		if (!Plan.bActive || !Plan.bGpuComposite || Plan.Layers.Num() == 0)
		{
			continue;
		}
		const FGpuLayer* Host = GpuLayers.Find(Plan.Layers[0].Serial);
		if (!Host || !Host->Texture.IsValid())
		{
			continue;
		}
		uint64 NewestCopy = 0;
		for (const FLayer& Layer : Plan.Layers)
		{
			if (const FGpuLayer* Copied = GpuLayers.Find(Layer.Serial))
			{
				NewestCopy = FMath::Max(NewestCopy, Copied->CopySerial);
			}
		}
		FUnrealCanvasSharedTextureOutput* Output = Plan.bPublishPaused ? nullptr : Plan.SharedOutput.Get();
		const bool bShotWaiting = PendingGpuShots.ContainsByPredicate([&Plan](const FPendingGpuShot& Shot)
		{
			return Shot.ShareId == Plan.ShareId && !Shot.Readback.IsValid();
		});
		if (!Output && !bShotWaiting)
		{
			continue;
		}
		FGpuShare& GpuShare = GpuShares.FindOrAdd(Plan.ShareId);
		const bool bChanged = NewestCopy > GpuShare.CompositedSerial || !IsSameLayers(GpuShare.Layers, Plan.Layers);
		if (!bChanged && !bShotWaiting && !(Output && Output->WantsFrame_RenderThread()))
		{
			continue;
		}
		GpuShare.CompositedSerial = NewestCopy;
		GpuShare.Layers = Plan.Layers;

		FRDGBuilder GraphBuilder(RHICmdList, RDG_EVENT_NAME("UnrealCanvasWindowShareComposite"));
		FRDGTextureRef Composite = AddGpuComposite(GraphBuilder, Plan, *Host);
		if (Output && Output->Publish_RenderThread(GraphBuilder, Composite))
		{
			GpuPublishes.fetch_add(1, std::memory_order_relaxed);
		}
		for (FPendingGpuShot& Shot : PendingGpuShots)
		{
			if (Shot.ShareId == Plan.ShareId && !Shot.Readback.IsValid())
			{
				Shot.Readback = MakeUnique<FRHIGPUTextureReadback>(TEXT("UnrealCanvasWindowShareGpuShot"));
				Shot.Size = Composite->Desc.Extent;
				AddEnqueueCopyPass(GraphBuilder, Shot.Readback.Get(), Composite);
			}
		}
		GraphBuilder.Execute();
		GpuComposites.fetch_add(1, std::memory_order_relaxed);
	}
}

void FUnrealCanvasWindowCapture::FShared::PollGpuShots()
{
	for (int32 Index = PendingGpuShots.Num() - 1; Index >= 0; --Index)
	{
		FPendingGpuShot& Shot = PendingGpuShots[Index];
		if (!Shot.Readback.IsValid() || !Shot.Readback->IsReady())
		{
			continue;
		}
		FGpuShot Finished;
		Finished.ShareId = Shot.ShareId;
		Finished.Path = MoveTemp(Shot.Path);
		Finished.Size = Shot.Size;
		int32 RowPitchPixels = 0;
		const FColor* Mapped = static_cast<const FColor*>(Shot.Readback->Lock(RowPitchPixels));
		if (Mapped && RowPitchPixels >= Shot.Size.X)
		{
			// The composite is BGRA8, FColor's own byte order.
			Finished.Pixels.SetNumUninitialized(Shot.Size.X * Shot.Size.Y);
			for (int32 Y = 0; Y < Shot.Size.Y; ++Y)
			{
				FMemory::Memcpy(Finished.Pixels.GetData() + Y * Shot.Size.X, Mapped + Y * RowPitchPixels, Shot.Size.X * sizeof(FColor));
			}
		}
		Shot.Readback->Unlock();
		PendingGpuShots.RemoveAt(Index);
		FScopeLock Lock(&GpuShotsLock);
		FinishedGpuShots.Add(MoveTemp(Finished));
	}
}

FUnrealCanvasWindowCapture::FUnrealCanvasWindowCapture()
	: Shared(MakeShared<FShared, ESPMode::ThreadSafe>())
{
}

FUnrealCanvasWindowCapture::~FUnrealCanvasWindowCapture()
{
	Stop();
}

void FUnrealCanvasWindowCapture::Start(FOnFrame OnFrame)
{
	if (IsRunning() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		return;
	}
	Shared->OnFrame = MoveTemp(OnFrame);
	ENQUEUE_RENDER_COMMAND(UnrealCanvasWindowShareStart)([Shared = Shared](FRHICommandListImmediate&)
	{
		Shared->bStopped = false;
	});
	bPollRun.store(true, std::memory_order_relaxed);
	PollThread = FThread(TEXT("UnrealCanvasWindowSharePoll"), [this]()
	{
		while (bPollRun.load(std::memory_order_relaxed))
		{
			if (Shared->PendingCopies.load(std::memory_order_relaxed) > 0 && !Shared->bPollQueued.exchange(true))
			{
				ENQUEUE_RENDER_COMMAND(UnrealCanvasWindowSharePoll)([Shared = Shared](FRHICommandListImmediate&)
				{
					Shared->bPollQueued.store(false);
					Shared->PollReadbacks();
					Shared->SubmitIfStalled();
				});
			}
			FPlatformProcess::SleepNoStats(0.001f);
		}
	});
	BackBufferHandle = FSlateApplication::Get().GetRenderer()->OnBackBufferReadyToPresent().AddLambda(
		[WeakShared = TWeakPtr<FShared, ESPMode::ThreadSafe>(Shared)](SWindow& Window, ISlateViewportProvider& ViewportProvider)
		{
			if (const TSharedPtr<FShared, ESPMode::ThreadSafe> Pinned = WeakShared.Pin())
			{
				Pinned->OnBackBufferReady(Window, ViewportProvider);
			}
		});
}

void FUnrealCanvasWindowCapture::Stop()
{
	if (!IsRunning())
	{
		return;
	}
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
	{
		FSlateApplication::Get().GetRenderer()->OnBackBufferReadyToPresent().Remove(BackBufferHandle);
	}
	BackBufferHandle.Reset();
	bPollRun.store(false, std::memory_order_relaxed);
	if (PollThread.IsJoinable())
	{
		PollThread.Join();
	}
	// Readbacks are render resources: they go now, on the render thread, while the RHI is up. One a worker still reads
	// goes when its unlock runs.
	ENQUEUE_RENDER_COMMAND(UnrealCanvasWindowShareStop)([Shared = Shared](FRHICommandListImmediate&)
	{
		Shared->bStopped = true;
		Shared->Plans.Reset();
		Shared->GpuLayers.Reset();
		Shared->GpuShares.Reset();
		Shared->PendingGpuShots.Reset();
		Shared->PendingCopies.store(0, std::memory_order_relaxed);
		for (TPair<uint64, TUniquePtr<FShared::FRing>>& Entry : Shared->Rings)
		{
			for (FShared::FSlot& Slot : Entry.Value->Slots)
			{
				const bool bMappedByWorker = Slot.bInUse && !Slot.bCopyPending;
				if (!bMappedByWorker)
				{
					Slot.Readback.Reset();
					Slot.bInUse = false;
					Slot.bCopyPending = false;
				}
			}
		}
	});
	FlushRenderingCommands();
}

FString FUnrealCanvasWindowCapture::GetLastLayerReport() const
{
	FScopeLock Lock(&Shared->PixelsLock);
	return Shared->LastLayerReport;
}

FUnrealCanvasWindowCapture::FStats FUnrealCanvasWindowCapture::GetStats() const
{
	FStats Stats;
	Stats.Copies = Shared->Copies.load(std::memory_order_relaxed);
	Stats.CopyMs = Shared->CopyMicros.load(std::memory_order_relaxed) / 1000.0;
	Stats.Conversions = Shared->Conversions.load(std::memory_order_relaxed);
	Stats.ConvertMs = Shared->ConvertMicros.load(std::memory_order_relaxed) / 1000.0;
	Stats.Composites = Shared->Composites.load(std::memory_order_relaxed);
	Stats.CompositeMs = Shared->CompositeMicros.load(std::memory_order_relaxed) / 1000.0;
	Stats.Skipped = Shared->Skipped.load(std::memory_order_relaxed);
	Stats.StallSubmits = Shared->StallSubmits.load(std::memory_order_relaxed);
	Stats.GpuCopies = Shared->GpuCopies.load(std::memory_order_relaxed);
	Stats.GpuComposites = Shared->GpuComposites.load(std::memory_order_relaxed);
	Stats.GpuPublishes = Shared->GpuPublishes.load(std::memory_order_relaxed);
	return Stats;
}

void FUnrealCanvasWindowCapture::SetPlans(TArray<FPlan> Plans)
{
	ENQUEUE_RENDER_COMMAND(UnrealCanvasWindowSharePlans)([Shared = Shared, Plans = MoveTemp(Plans)](FRHICommandListImmediate&) mutable
	{
		Shared->SetPlans_RenderThread(MoveTemp(Plans));
	});
}

void FUnrealCanvasWindowCapture::CompositeGpu()
{
	if (!IsRunning())
	{
		return;
	}
	ENQUEUE_RENDER_COMMAND(UnrealCanvasWindowShareGpuComposite)([Shared = Shared](FRHICommandListImmediate& RHICmdList)
	{
		Shared->CompositeGpu_RenderThread(RHICmdList);
	});
}

void FUnrealCanvasWindowCapture::RequestGpuShot(uint32 ShareId, const FString& Path)
{
	ENQUEUE_RENDER_COMMAND(UnrealCanvasWindowShareGpuShot)([Shared = Shared, ShareId, Path](FRHICommandListImmediate&)
	{
		FShared::FPendingGpuShot& Shot = Shared->PendingGpuShots.AddDefaulted_GetRef();
		Shot.ShareId = ShareId;
		Shot.Path = Path;
	});
}

TArray<FUnrealCanvasWindowCapture::FGpuShot> FUnrealCanvasWindowCapture::TakeGpuShots()
{
	FScopeLock Lock(&Shared->GpuShotsLock);
	return MoveTemp(Shared->FinishedGpuShots);
}

bool FUnrealCanvasWindowCapture::IsGpuCompositeUnsupported(uint32 ShareId) const
{
	FScopeLock Lock(&Shared->GpuUnsupportedLock);
	return Shared->GpuUnsupportedShares.Contains(ShareId);
}
