// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PixelCaptureCapturerRHIToBGRACPU.h"

#include "PixelCaptureInputFrameRHI.h"
#include "PixelCaptureOutputFrameBGRA.h"
#include "PixelCaptureBufferFormat.h"
#include "PixelCaptureUtils.h"
#include "Async/Async.h"
#include "Containers/UnrealString.h"

#include "libyuv/convert.h"

TSharedPtr<FPixelCaptureCapturerRHIToBGRACPU> FPixelCaptureCapturerRHIToBGRACPU::Create(FPixelCaptureCapturerConfig Config)
{
	return TSharedPtr<FPixelCaptureCapturerRHIToBGRACPU>(new FPixelCaptureCapturerRHIToBGRACPU(Config));
}

FPixelCaptureCapturerRHIToBGRACPU::FPixelCaptureCapturerRHIToBGRACPU(FPixelCaptureCapturerConfig& Config)
	: FPixelCaptureCapturer(Config)
{
}

FPixelCaptureCapturerRHIToBGRACPU::~FPixelCaptureCapturerRHIToBGRACPU()
{
}

IPixelCaptureOutputFrame* FPixelCaptureCapturerRHIToBGRACPU::CreateOutputBuffer(int32 InputWidth, int32 InputHeight)
{
	return new FPixelCaptureOutputFrameBGRA(MakeShared<FPixelCaptureBufferBGRA>(Config.OutputResolution.X, Config.OutputResolution.Y));
}

void FPixelCaptureCapturerRHIToBGRACPU::Initialize(int32 InputWidth, int32 InputHeight)
{
	FRHITextureCreateDesc TextureDesc =
		FRHITextureCreateDesc::Create2D(TEXT("FPixelCaptureCapturerRHIToBGRACPU StagingTexture"), Config.OutputResolution.X, Config.OutputResolution.Y, EPixelFormat::PF_B8G8R8A8)
			.SetClearValue(FClearValueBinding::None)
			.SetFlags(ETextureCreateFlags::RenderTargetable)
			.SetInitialState(ERHIAccess::CopySrc)
			.DetermineInititialState();

	if (RHIGetInterfaceType() == ERHIInterfaceType::Vulkan)
	{
		TextureDesc.AddFlags(ETextureCreateFlags::External);
	}
	else
	{
		TextureDesc.AddFlags(ETextureCreateFlags::Shared);
	}

	FRHICommandListImmediate& RHICmdList = FRHICommandListImmediate::Get();
	StagingTexture = RHICmdList.CreateTexture(TextureDesc);

	TextureReader = MakeShared<FRHIGPUTextureReadback>(TEXT("FPixelCaptureCapturerRHIToBGRACPUReadback"));

	FPixelCaptureCapturer::Initialize(InputWidth, InputHeight);
}

void FPixelCaptureCapturerRHIToBGRACPU::BeginProcess(const IPixelCaptureInputFrame& InputFrame, TSharedPtr<IPixelCaptureOutputFrame> OutputBuffer)
{
	SetIsBusy(true);

	checkf(InputFrame.GetType() == StaticCast<int32>(PixelCaptureBufferFormat::FORMAT_RHI), TEXT("Incorrect source frame coming into frame capture process."));

	UE::PixelCapture::MarkCPUWorkStart(OutputBuffer);

	const FPixelCaptureInputFrameRHI& RHISourceFrame = StaticCast<const FPixelCaptureInputFrameRHI&>(InputFrame);
	FTextureRHIRef					  SourceTexture = RHISourceFrame.FrameTexture;

	FRHICommandListImmediate& RHICmdList = FRHICommandListExecutor::GetImmediateCommandList();

	RHICmdList.EnqueueLambda([this, OutputBuffer](FRHICommandListImmediate&) { UE::PixelCapture::MarkGPUWorkStart(OutputBuffer); });

	RHICmdList.Transition(FRHITransitionInfo(SourceTexture, ERHIAccess::Unknown, ERHIAccess::CopySrc));
	RHICmdList.Transition(FRHITransitionInfo(StagingTexture, ERHIAccess::CopySrc, ERHIAccess::CopyDest));
	CopyTexture(RHICmdList, SourceTexture, StagingTexture, nullptr);
	RHICmdList.Transition(FRHITransitionInfo(StagingTexture, ERHIAccess::CopyDest, ERHIAccess::CopySrc));

	UE::PixelCapture::MarkCPUWorkEnd(OutputBuffer);

	TextureReader->EnqueueCopy(RHICmdList, StagingTexture, FIntVector(0, 0, 0), 0, FIntVector(StagingTexture->GetSizeXY().X, StagingTexture->GetSizeXY().Y, 0));

	// by adding this shared ref to the rhi lambda we can ensure that 'this' will not be destroyed
	// until after the rhi thread is done with it, so all the commands will still have valid references.
	TSharedRef<FPixelCaptureCapturerRHIToBGRACPU> ThisRHIRef = StaticCastSharedRef<FPixelCaptureCapturerRHIToBGRACPU>(AsShared());
	RHICmdList.EnqueueLambda([ThisRHIRef, OutputBuffer](FRHICommandListImmediate&) {
		ThisRHIRef->CheckComplete(OutputBuffer);
	});
}

void FPixelCaptureCapturerRHIToBGRACPU::CheckComplete(TSharedPtr<IPixelCaptureOutputFrame> OutputBuffer)
{
	if (!TextureReader->IsReady())
	{
		TSharedRef<FPixelCaptureCapturerRHIToBGRACPU> ThisRHIRef = StaticCastSharedRef<FPixelCaptureCapturerRHIToBGRACPU>(AsShared());
		AsyncTask(ENamedThreads::AnyBackgroundHiPriTask, [ThisRHIRef, OutputBuffer]() { ThisRHIRef->CheckComplete(OutputBuffer); });
	}
	else
	{
		TSharedRef<FPixelCaptureCapturerRHIToBGRACPU> ThisRHIRef = StaticCastSharedRef<FPixelCaptureCapturerRHIToBGRACPU>(AsShared());
		AsyncTask(ENamedThreads::ActualRenderingThread, [ThisRHIRef, OutputBuffer]() { ThisRHIRef->OnRHIStageComplete(OutputBuffer); });
	}
}

void FPixelCaptureCapturerRHIToBGRACPU::OnRHIStageComplete(TSharedPtr<IPixelCaptureOutputFrame> OutputBuffer)
{
	UE::PixelCapture::MarkGPUWorkEnd(OutputBuffer);

	int32 OutRowPitchInPixels = 0;
	void* PixelData = TextureReader->Lock(OutRowPitchInPixels);

	TSharedPtr<FPixelCaptureOutputFrameBGRA> OutputBGRABuffer = StaticCastSharedPtr<FPixelCaptureOutputFrameBGRA>(OutputBuffer);
	TSharedPtr<FPixelCaptureBufferBGRA> BGRABuffer = OutputBGRABuffer->GetBGRABuffer();
	// Copy accounting for stride differences
	libyuv::ARGBCopy(
		static_cast<uint8*>(PixelData),
		OutRowPitchInPixels * 4,
		BGRABuffer->GetMutableData(),
		BGRABuffer->GetWidth() * 4,
		BGRABuffer->GetWidth(),
		BGRABuffer->GetHeight());

	TextureReader->Unlock();

	EndProcess(OutputBuffer);
	SetIsBusy(false);
}