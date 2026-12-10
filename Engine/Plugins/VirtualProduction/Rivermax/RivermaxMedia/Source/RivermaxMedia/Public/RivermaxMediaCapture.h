// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/CriticalSection.h"
#include "MediaCapture.h"

#include "IRivermaxOutputStream.h"
#include "Misc/FrameRate.h"
#include "RivermaxMediaOutput.h"
#include "RivermaxTypes.h"

#include "RivermaxMediaCapture.generated.h"


class URivermaxMediaOutput;

/**
 * Output Media for Rivermax streams.
 */
UCLASS(BlueprintType)
class RIVERMAXMEDIA_API URivermaxMediaCapture : public UMediaCapture, public UE::RivermaxCore::IRivermaxOutputStreamListener
{
	GENERATED_BODY()

public:
	/** Rivermax capture specific API to provide stream options access */
	UE::RivermaxCore::FRivermaxOutputOptions GetOutputOptions() const;

	/** Returns information about last presented frame on the output stream */
	void GetLastPresentedFrameInformation(UE::RivermaxCore::FPresentedFrameInfo& OutFrameInfo) const;

	//~ Begin UObject interface
	virtual void BeginDestroy() override;
	//~ End UObject interface

public:

	//~ Begin UMediaCapture interface
	virtual bool HasFinishedProcessing() const override;
protected:
	virtual bool ValidateMediaOutput() const override;
	virtual bool InitializeCapture() override;
	virtual bool UpdateSceneViewportImpl(TSharedPtr<FSceneViewport>& InSceneViewport) override;
	virtual bool UpdateRenderTargetImpl(UTextureRenderTarget2D* InRenderTarget) override;
	virtual void StopCaptureImpl(bool bAllowPendingFrameToBeProcess) override;
	virtual bool ShouldCaptureRHIResource() const override;
	/** GPUDirect copies with CUDA, which doesn't know when the conversion is done on the GPU. */
	virtual bool ShouldFenceRHIResourceCapture() const override { return true; }
	virtual void OnFrameCaptured_RenderingThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, void* InBuffer, int32 Width, int32 Height, int32 BytesPerRow) override;
	virtual void OnRHIResourceCaptured_RenderingThread(FRHICommandListImmediate& RHICmdList, const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, FBufferRHIRef InBuffer) override;
	virtual void OnRHIResourceCaptured_AnyThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, FBufferRHIRef InBuffer) override;
	virtual void OnFrameCaptured_AnyThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, const FMediaCaptureResourceData& InResourceData) override;
	virtual bool SupportsAnyThreadCapture() const override
	{
		return true;
	}
	virtual bool SupportsAutoRestart() const
	{
		return true;
	}

	/** For custom conversion, methods that need to be overriden */
	virtual FIntPoint GetCustomOutputSize(const FIntPoint& InSize) const override;
	virtual EMediaCaptureResourceType GetCustomOutputResourceType() const override;
	virtual FRDGBufferDesc GetCustomBufferDescription(const FIntPoint& InDesiredSize) const override;
	virtual void OnCustomCapture_RenderingThread(FRDGBuilder& GraphBuilder, const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, FRDGTextureRef InSourceTexture, FRDGBufferRef OutputBuffer, const FRHICopyTextureInfo& CopyInfo, FVector2D CropU, FVector2D CropV) override;
	virtual bool IsOutputSynchronizationSupported() const override { return true; }

#if WITH_EDITOR
	virtual FString GetAnalyticsEventPrefix() const override;
	virtual void GetAnalyticsEventAttributes(const FString& EventName, TArray<FAnalyticsEventAttribute>& InOutAttributes) const override;
#endif
	//~ End UMediaCapture interface

	//~ Begin UObject interface
	virtual bool IsReadyForFinishDestroy();
	//~ End UObject interface

	//~ Begin IRivermaxOutputStreamListener interface
	virtual void OnInitializationCompleted(bool bHasSucceed) override;
	virtual void OnStreamError() override;
	virtual void OnPreFrameEnqueue() override;
	//~ End IRivermaxOutputStreamListener interface

private:
	/** Initializes capture and launches stream creation. */
	bool Initialize(const UE::RivermaxCore::FRivermaxOutputOptions& InMediaOutput);

	/**
	 * Checks whether the provided options are valid to start the capture.
	 * Resolves the interface address and ensures the resolution is aligned to the nearest pixel group.
	 * Returns false if the stream cannot be configured based on the provided settings.
	 */
	bool ConfigureCapture() const;

	/** Adds a pass reserving a spot for the frame being captured, after its conversion. */
	void AddFrameReservationPass(FRDGBuilder& GraphBuilder, uint64 FrameIdentifier);

	/** Stops a GPUDirect capture once the framework no longer fences its frames. Returns true if the capture is unfenced. */
	bool StopIfGPUDirectUnfenced();

	/** Common method called for non gpudirect route when a frame is captured, either from render thread or any thread  */
	void OnFrameCapturedInternal_AnyThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, void* InBuffer, int32 Width, int32 Height, int32 BytesPerRow);

	/** Common method called for gpudirect route when a frame is captured, either from render thread or any thread  */
	void OnRHIResourceCapturedInternal_AnyThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, FBufferRHIRef InBuffer);

	/** Releases teardown waiters once frames are deactivated, ahead of the framework's flush before StopCaptureImpl(). */
	void ReleaseTeardownWaitersOnStateChanged();

	/** Unblocks queued RHI work parked in a frame reservation. */
	void ReleaseTeardownWaiters();

private:

	TStaticArray<TUniquePtr<UE::RivermaxCore::IRivermaxOutputStream>, static_cast<uint32>(UE::RivermaxCore::ERivermaxStreamType::MAX)> Streams;
	/** Set of options used to configure output stream */
	UE::RivermaxCore::FRivermaxOutputOptions Options;

	/** Whether capture is active. Used to be queried by sync task */
	std::atomic<bool> bIsActive;

	/** Read by the any-thread capture callbacks using Streams, written while StopCaptureImpl() destroys them. */
	FRWLock StreamsLock;

	/** ShouldCaptureRHIResource() result, fixed by Initialize() so the SyncThread never reads Streams. */
	std::atomic<bool> bIsGPUDirectCapture = false;
};
