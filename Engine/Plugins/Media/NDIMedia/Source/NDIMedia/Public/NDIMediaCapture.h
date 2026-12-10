// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaCapture.h"
#include "HAL/CriticalSection.h"

#include "NDIMediaCapture.generated.h"

class UNDIMediaOutput;
class UNDIMediaSubsystem;

/**
 * 
 */
UCLASS()
class NDIMEDIA_API UNDIMediaCapture : public UMediaCapture
{
	GENERATED_BODY()

public:
	virtual ~UNDIMediaCapture();

protected:
	//~ Begin UMediaCapture
	virtual void OnFrameCaptured_RenderingThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, void* InBuffer, int32 Width, int32 Height, int32 BytesPerRow) override;
	virtual void OnFrameCaptured_AnyThread(const FCaptureBaseData& InBaseData, TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> InUserData, const FMediaCaptureResourceData& InResourceData) override;
	virtual bool InitializeCapture() override;
	virtual bool PostInitializeCaptureViewport(TSharedPtr<FSceneViewport>& InSceneViewport) override;
	virtual bool PostInitializeCaptureRenderTarget(UTextureRenderTarget2D* InRenderTarget) override;
	virtual bool PostInitializeCaptureRHIResource(const FRHICaptureResourceDescription& InResourceDescription) override;
	virtual bool PostInitializeCaptureMediaTexture(UMediaTexture* InMediaTexture) override;
	virtual bool UpdateAudioDeviceImpl(const FAudioDeviceHandle& InAudioDeviceHandle) override;
	virtual void StopCaptureImpl(bool bAllowPendingFrameToBeProcess) override;
	virtual bool SupportsAnyThreadCapture() const override;
	/** Final, since the captured frames take its user data to be the frame metadata. */
	virtual TSharedPtr<FMediaCaptureUserData, ESPMode::ThreadSafe> GetCaptureFrameUserData_GameThread() override final;
	
#if WITH_EDITOR
	virtual bool ShouldAutoRecordCaptureStartedEvent() const override;
	virtual FString GetAnalyticsEventPrefix() const override;
#endif
	//~ End UMediaCapture

private:
	friend UNDIMediaSubsystem;

	/** The output the capture started with, kept until the capture stops even if MediaOutput changes. Null when stopped. */
	UNDIMediaOutput* GetCapturedMediaOutput() const;

	/**
	 * Queues an XML metadata frame for the receivers connected to this capture, sent at the next exchange. Called on the
	 * game thread.
	 * @return false if the capture is not sending, or too many frames are already waiting.
	 */
	bool SendMetadata(const FString& InData, int64 InNDITimecode);

	/**
	 * Takes the metadata frames the receivers sent, and updates the tally and connection count. Exchanges first when no
	 * video frame is being sent, so metadata keeps moving while the capture sends no video. Called on the game thread.
	 */
	void PollReceivers(TArray<TPair<FString, int64>>& OutMetadata);

	/**
	 * Gets the tally as of the last PollReceivers. Called on the game thread.
	 * @return false if the capture is not sending.
	 */
	bool GetTally(bool& bOutOnProgram, bool& bOutOnPreview) const;

	/** Returns the number of receivers as of the last PollReceivers, or 0 if the capture is not sending. Game thread. */
	int32 GetNumConnections() const;

	bool StartNewCapture();

private:
	FCriticalSection CaptureInstanceCriticalSection;

	// @note:
	// It is unclear at this point of our design if UNDIMediaCapture should 
	// be public, but because it is, to maximize our options for now, we don't
	// want NDI SDK headers to be public with it, so we use a pimpl for now.

	// Private implementation

	class FNDICaptureInstance;

	/**
	 * Created and deleted under CaptureInstanceCriticalSection. While the capture runs, only the game thread creates or
	 * deletes it, so the game thread can read it without the lock; other threads use it under the lock.
	 */
	FNDICaptureInstance* CaptureInstance = nullptr;
};
