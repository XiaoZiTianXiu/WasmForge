// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaOutput.h"

#include "MediaIOCoreDefinitions.h"
#include "UObject/ObjectMacros.h"

#include "SharedMemoryMediaOutput.generated.h"


/**
 * Output information for a SharedMemory media capture.
 */
UCLASS(BlueprintType)
class SHAREDMEMORYMEDIA_API USharedMemoryMediaOutput : public UMediaOutput
{
	GENERATED_BODY()

public:

	/** Shared memory will be opened by using this name. Should be unique per media output. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Output")
	FString UniqueName = TEXT("UniqueName");

	/** If checked, the alpha channel of the texture will be inverted */
	UPROPERTY(EditAnywhere, AdvancedDisplay, BlueprintReadWrite, Category = "Output")
	bool bInvertAlpha = true;

	/**
	 * If checked, the texture can be shared across different GPUs. Disable if not needed for faster performance.
	 * Vulkan copies through shared system memory and requires host-memory import support on each GPU.
	 */
	UPROPERTY(EditAnywhere, AdvancedDisplay, BlueprintReadWrite, Category = "Output")
	bool bCrossGpu = true;

	/**
	 * If checked, a shared texture is reused only once every connected receiver has released it, waiting up to half a
	 * second for them. Uncheck it when receivers must not slow this process down (a viewer that can be throttled or
	 * closed at any time). A receiver that holds on to a frame for longer than the shared buffers last may then see a
	 * torn frame.
	 */
	UPROPERTY(EditAnywhere, AdvancedDisplay, BlueprintReadWrite, Category = "Output")
	bool bWaitForReceivers = true;

public:
	
	//~ Begin UMediaOutput interface
	virtual bool Validate(FString& FailureReason) const override;
	virtual FIntPoint GetRequestedSize() const override;
	virtual EPixelFormat GetRequestedPixelFormat() const override;
	virtual EMediaCaptureConversionOperation GetConversionOperation(EMediaCaptureSourceType InSourceType) const override;

protected:
	virtual UMediaCapture* CreateMediaCaptureImpl() override;
	//~ End UMediaOutput interface

};
