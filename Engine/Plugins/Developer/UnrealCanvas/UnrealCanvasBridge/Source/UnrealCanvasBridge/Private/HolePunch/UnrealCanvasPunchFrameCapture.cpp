// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchFrameCapture.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/Base64.h"
#include "Modules/ModuleManager.h"
#include "RHICommandList.h"
#include "RHIGPUReadback.h"
#include "RHISurfaceDataConversion.h"
#include "RenderingThread.h"
#include "Tasks/Task.h"

namespace UnrealCanvasPunchFrameCaptureDefs
{
	/** The still is shown in place of the picture while it hides, never larger than the panel: wider frames are
	 *  scaled down, which also keeps the data URL the web receives small. */
	static constexpr int32 MaxWidth = 1920;
	static constexpr int32 JpegQuality = 85;
}

struct FUnrealCanvasPunchFrameCapture::FShared
{
	FCriticalSection Lock;

	// Game thread, and the render thread through Complete, under Lock.
	TArray<TFunction<void(const FString&)>> Waiters;
	/** From a request until its callers are answered. */
	bool bBusy = false;
	/** A poll is queued on the render thread. */
	bool bPollQueued = false;
	/** Degrees counterclockwise the capture turns to stand upright, set by the request that started it. */
	int32 RotationCCW = 0;

	// Render thread only.
	/** Reused while the source keeps its format and size, which is what FRHIGPUTextureReadback assumes. */
	TUniquePtr<FRHIGPUTextureReadback> Readback;
	EPixelFormat Format = PF_Unknown;
	FIntPoint Size = FIntPoint::ZeroValue;
	/** A copy is queued and not yet mapped. */
	bool bCopyPending = false;

	// Loaded on the game thread at construction, used by the worker.
	IImageWrapperModule* ImageWrapper = nullptr;

	/** The core-ticker poll while a capture runs. It removes itself when the capture is done or this is gone. */
	FTSTicker::FDelegateHandle Poller;

	~FShared()
	{
		FTSTicker::RemoveTicker(Poller);
	}
};

namespace UnrealCanvasPunchFrameCaptureImpl
{
	using FShared = FUnrealCanvasPunchFrameCapture::FShared;

	/** What ReadSurfaceData converts (ConvertRAWSurfaceDataToFColor asserts on anything else). R16G16B16A16_UNORM
	 *  has A16B16G16R16's layout and is read as that. */
	static EPixelFormat ConvertibleFormat(const EPixelFormat Format)
	{
		switch (Format)
		{
		case PF_B8G8R8A8:
		case PF_R8G8B8A8:
		case PF_A2B10G10R10:
		case PF_FloatRGBA:
		case PF_FloatRGB:
		case PF_FloatR11G11B10:
		case PF_A32B32G32R32F:
		case PF_A16B16G16R16:
		case PF_G16R16:
		case PF_G16:
		case PF_G8:
		case PF_R8G8:
			return Format;
		case PF_R16G16B16A16_UNORM:
			return PF_A16B16G16R16;
		default:
			return PF_Unknown;
		}
	}

	static bool Poll(const TSharedRef<FShared, ESPMode::ThreadSafe>& Shared);

	/** Answers every waiting caller on the game thread and frees the capture for the next request. */
	static void Complete(const TSharedRef<FShared, ESPMode::ThreadSafe>& Shared, FString Url)
	{
		AsyncTask(ENamedThreads::GameThread, [Shared, Url = MoveTemp(Url)]()
		{
			TArray<TFunction<void(const FString&)>> Waiters;
			{
				FScopeLock Lock(&Shared->Lock);
				Waiters = MoveTemp(Shared->Waiters);
				Shared->bBusy = false;
			}
			for (TFunction<void(const FString&)>& Waiter : Waiters)
			{
				Waiter(Url);
			}
		});
	}

	/** A box filter by a whole factor: cheap, and a still shown while the picture moves needs no better. */
	static void Shrink(const TArray<FColor>& In, const int32 Width, const int32 Height, const int32 Factor,
		TArray<FColor>& Out, int32& OutWidth, int32& OutHeight)
	{
		OutWidth = Width / Factor;
		OutHeight = Height / Factor;
		Out.SetNumUninitialized(OutWidth * OutHeight);
		const int32 Count = Factor * Factor;
		for (int32 Y = 0; Y < OutHeight; ++Y)
		{
			for (int32 X = 0; X < OutWidth; ++X)
			{
				uint32 R = 0, G = 0, B = 0;
				for (int32 DY = 0; DY < Factor; ++DY)
				{
					const FColor* Row = In.GetData() + (Y * Factor + DY) * Width + X * Factor;
					for (int32 DX = 0; DX < Factor; ++DX)
					{
						R += Row[DX].R;
						G += Row[DX].G;
						B += Row[DX].B;
					}
				}
				Out[Y * OutWidth + X] = FColor(R / Count, G / Count, B / Count, 255);
			}
		}
	}

	/** Turns Pixels (Width x Height) by RotationCCW degrees counterclockwise, swapping the sides at a quarter turn. */
	static void TurnUpright(TArray<FColor>& Pixels, int32& Width, int32& Height, const int32 RotationCCW)
	{
		if (RotationCCW != 90 && RotationCCW != 180 && RotationCCW != 270)
		{
			return;
		}
		TArray<FColor> Turned;
		Turned.SetNumUninitialized(Pixels.Num());
		// Where (X, Y) lands once turned: the texture's right edge goes to the top at 90.
		for (int32 Y = 0; Y < Height; ++Y)
		{
			const FColor* Row = Pixels.GetData() + Y * Width;
			if (RotationCCW == 90)
			{
				for (int32 X = 0; X < Width; ++X)
				{
					Turned[(Width - 1 - X) * Height + Y] = Row[X];
				}
			}
			else if (RotationCCW == 180)
			{
				for (int32 X = 0; X < Width; ++X)
				{
					Turned[(Height - 1 - Y) * Width + (Width - 1 - X)] = Row[X];
				}
			}
			else
			{
				for (int32 X = 0; X < Width; ++X)
				{
					Turned[X * Height + (Height - 1 - Y)] = Row[X];
				}
			}
		}
		Pixels = MoveTemp(Turned);
		if (RotationCCW != 180)
		{
			Swap(Width, Height);
		}
	}

	/** Converts the mapped copy (rows of PitchBytes), shrinks it to MaxWidth, turns it upright and encodes a JPEG
	 *  data URL. */
	static FString Encode(IImageWrapperModule* ImageWrapper, const EPixelFormat Format, const FIntPoint Size, uint8* Mapped,
		const uint32 PitchBytes, const int32 RotationCCW)
	{
		using namespace UnrealCanvasPunchFrameCaptureDefs;
		if (!ImageWrapper)
		{
			return FString();
		}
		TArray<FColor> Pixels;
		Pixels.SetNumUninitialized(Size.X * Size.Y);
		if (!ConvertRAWSurfaceDataToFColor(Format, Size.X, Size.Y, Mapped, PitchBytes, Pixels.GetData(), FReadSurfaceDataFlags()))
		{
			return FString();
		}
		int32 Width = Size.X;
		int32 Height = Size.Y;
		if (const int32 Factor = FMath::DivideAndRoundUp(Width, MaxWidth); Factor > 1)
		{
			TArray<FColor> Small;
			Shrink(Pixels, Width, Height, Factor, Small, Width, Height);
			Pixels = MoveTemp(Small);
		}
		else
		{
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
		}

		TurnUpright(Pixels, Width, Height, RotationCCW);

		const TSharedPtr<IImageWrapper> Jpeg = ImageWrapper->CreateImageWrapper(EImageFormat::JPEG);
		if (!Jpeg.IsValid() || !Jpeg->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Width, Height, ERGBFormat::BGRA, 8))
		{
			return FString();
		}
		const TArray64<uint8> Data = Jpeg->GetCompressed(JpegQuality);
		return TEXT("data:image/jpeg;base64,") + FBase64::Encode(Data.GetData(), Data.Num());
	}
}

FUnrealCanvasPunchFrameCapture::FUnrealCanvasPunchFrameCapture()
	: Shared(MakeShared<FShared, ESPMode::ThreadSafe>())
{
	Shared->ImageWrapper = &FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
}

FUnrealCanvasPunchFrameCapture::~FUnrealCanvasPunchFrameCapture()
{
	// A capture in flight still finishes and frees its readback with the last reference; it has no one to answer.
	TArray<TFunction<void(const FString&)>> Waiters;
	{
		FScopeLock Lock(&Shared->Lock);
		Waiters = MoveTemp(Shared->Waiters);
	}
	for (TFunction<void(const FString&)>& Waiter : Waiters)
	{
		Waiter(FString());
	}
}

void FUnrealCanvasPunchFrameCapture::Request(TFunction<FRHITexture*()> GetSource, TFunction<void(const FString&)> Done, const int32 RotationCCW)
{
	{
		FScopeLock Lock(&Shared->Lock);
		Shared->Waiters.Add(MoveTemp(Done));
		if (Shared->bBusy)
		{
			return;
		}
		Shared->bBusy = true;
		Shared->RotationCCW = RotationCCW;
	}

	// Polled every engine tick until answered, whether or not the owner ticks. Weak: a capture outliving its owner
	// still finishes (the render commands hold it), and the poll stops once nothing does.
	FTSTicker::RemoveTicker(Shared->Poller);
	Shared->Poller = FTSTicker::GetCoreTicker().AddTicker(TEXT("UnrealCanvasPunchFrameCapture"), 0.0f,
		[WeakShared = TWeakPtr<FShared, ESPMode::ThreadSafe>(Shared)](float)
		{
			const TSharedPtr<FShared, ESPMode::ThreadSafe> Pinned = WeakShared.Pin();
			return Pinned.IsValid() && UnrealCanvasPunchFrameCaptureImpl::Poll(Pinned.ToSharedRef());
		});

	ENQUEUE_RENDER_COMMAND(UnrealCanvasPunchFrameCaptureCopy)(
		[Shared = Shared, GetSource = MoveTemp(GetSource)](FRHICommandListImmediate& RHICmdList)
		{
			FRHITexture* Source = GetSource ? GetSource() : nullptr;
			if (!Source)
			{
				UnrealCanvasPunchFrameCaptureImpl::Complete(Shared, FString());
				return;
			}
			const FIntPoint Size = Source->GetSizeXY();
			if (Size.X <= 0 || Size.Y <= 0 || UnrealCanvasPunchFrameCaptureImpl::ConvertibleFormat(Source->GetFormat()) == PF_Unknown)
			{
				UnrealCanvasPunchFrameCaptureImpl::Complete(Shared, FString());
				return;
			}
			if (!Shared->Readback.IsValid() || Shared->Format != Source->GetFormat() || Shared->Size != Size)
			{
				Shared->Readback = MakeUnique<FRHIGPUTextureReadback>(TEXT("UnrealCanvasPunchFrameCapture"));
				Shared->Format = Source->GetFormat();
				Shared->Size = Size;
			}
			// The source rests as a shader resource (a media texture's, a viewport's): copyable only while in CopySrc.
			RHICmdList.Transition(FRHITransitionInfo(Source, ERHIAccess::Unknown, ERHIAccess::CopySrc));
			Shared->Readback->EnqueueCopy(RHICmdList, Source);
			RHICmdList.Transition(FRHITransitionInfo(Source, ERHIAccess::CopySrc, ERHIAccess::SRVMask));
			Shared->bCopyPending = true;
		});
}

/** Game thread, every engine tick while a capture runs: queues a render-thread check of the copy. False once the
 *  capture is answered, which removes the ticker. */
bool UnrealCanvasPunchFrameCaptureImpl::Poll(const TSharedRef<FShared, ESPMode::ThreadSafe>& Shared)
{
	{
		FScopeLock Lock(&Shared->Lock);
		if (!Shared->bBusy)
		{
			return false;
		}
		if (Shared->bPollQueued)
		{
			return true;
		}
		Shared->bPollQueued = true;
	}

	ENQUEUE_RENDER_COMMAND(UnrealCanvasPunchFrameCapturePoll)(
		[Shared = Shared](FRHICommandListImmediate&)
		{
			if (!Shared->bCopyPending || !Shared->Readback->IsReady())
			{
				FScopeLock Lock(&Shared->Lock);
				Shared->bPollQueued = false;
				return;
			}
			Shared->bCopyPending = false;
			int32 RowPitchPixels = 0;
			uint8* Mapped = static_cast<uint8*>(Shared->Readback->Lock(RowPitchPixels));
			const EPixelFormat Format = UnrealCanvasPunchFrameCaptureImpl::ConvertibleFormat(Shared->Format);
			const FIntPoint Size = Shared->Size;
			const uint32 PitchBytes = static_cast<uint32>(RowPitchPixels) * GPixelFormats[Shared->Format].BlockBytes;
			int32 RotationCCW = 0;
			{
				FScopeLock Lock(&Shared->Lock);
				Shared->bPollQueued = false;
				RotationCCW = Shared->RotationCCW;
			}
			if (!Mapped || RowPitchPixels < Size.X)
			{
				Shared->Readback->Unlock();
				UnrealCanvasPunchFrameCaptureImpl::Complete(Shared, FString());
				return;
			}

			// The worker reads the mapped copy in place, so the render thread copies nothing. It stays mapped until
			// the worker is done, and the unlock runs before anyone is answered: the next copy cannot land in it.
			UE::Tasks::Launch(TEXT("UnrealCanvasPunchFrameCaptureEncode"),
				[Shared, Mapped, Format, Size, PitchBytes, RotationCCW]()
				{
					FString Url = UnrealCanvasPunchFrameCaptureImpl::Encode(Shared->ImageWrapper, Format, Size, Mapped, PitchBytes, RotationCCW);
					ENQUEUE_RENDER_COMMAND(UnrealCanvasPunchFrameCaptureUnlock)(
						[Shared, Url = MoveTemp(Url)](FRHICommandListImmediate&) mutable
						{
							Shared->Readback->Unlock();
							UnrealCanvasPunchFrameCaptureImpl::Complete(Shared, MoveTemp(Url));
						});
				});
		});
	return true;
}
