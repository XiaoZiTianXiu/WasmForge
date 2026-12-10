// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/CriticalSection.h"
#include "MediaCapture.h"

#include "RenderTargetMediaCapture.generated.h"


UCLASS()
class URenderTargetMediaCapture : public UMediaCapture
{
	GENERATED_BODY()

protected:

	virtual bool ShouldCaptureRHIResource() const override
	{ 
		return true; 
	}

	virtual void OnRHIResourceCaptured_RenderingThread(
		FRHICommandListImmediate& RHICmdList, 
		const FCaptureBaseData& InBaseData, 
		TSharedPtr<FMediaCaptureUserData, 
		ESPMode::ThreadSafe> InUserData, 
		FTextureRHIRef InTexture
	) override;

	virtual bool InitializeCapture() override;
	virtual bool PostInitializeCaptureViewport(TSharedPtr<FSceneViewport>& InSceneViewport) override;
	virtual bool PostInitializeCaptureRenderTarget(UTextureRenderTarget2D* InRenderTarget) override;
	virtual bool PostInitializeCaptureRHIResource(const FRHICaptureResourceDescription& InResourceDescription) override;
	virtual bool PostInitializeCaptureMediaTexture(UMediaTexture* InMediaTexture) override;
	virtual void StopCaptureImpl(bool bAllowPendingFrameToBeProcess) override;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> RenderTarget;

private:
	bool StartNewCapture(const FIntPoint& InSourceTargetSize, EPixelFormat InSourceTargetFormat);
	
	FCriticalSection RenderTargetCriticalSection;
};
