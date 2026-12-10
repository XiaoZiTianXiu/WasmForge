// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "CompositeCleanPlateCaptureSession.generated.h"

class UCompositePassColorKeyer;
class UTexture2D;
class UTextureRenderTarget2D;

/** An unsaved clean plate captured from a Color Keyer pass. Keep the session alive until it is saved or cancelled. The session does not keep the keyer's world alive. */
UCLASS(BlueprintType)
class COMPOSITEEDITOR_API UCompositeCleanPlateCaptureSession : public UObject
{
	GENERATED_BODY()

public:
	/** Whether the captured texture is available and the original keyer still exists. */
	UFUNCTION(BlueprintPure, Category = "Composite|Editor|Clean Plate")
	bool IsReady() const;

	/**
	 * Requires IsReady() when called, including a valid original keyer.
	 * Save the capture to a long package name such as /Game/Plates/CleanPlate and assign it to the keyer.
	 * Returns the saved texture on success, including when the keyer disappears during saving and assignment is skipped.
	 * Returns null on failure, leaving the capture available for a retry while IsReady() remains true.
	 * Always fails during Play In Editor.
	 */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Clean Plate")
	UTexture2D* SaveAsset(const FString& PackageName);

	/** Discard the unsaved capture and return whether the session was ready before cancellation. */
	UFUNCTION(BlueprintCallable, Category = "Composite|Editor|Clean Plate")
	bool Cancel();

	/** Discard any previous capture, then capture the keyer's current media frame. Returns false with no capture on failure. */
	bool Capture(UCompositePassColorKeyer* InKeyer);

private:
	/** Original keyer to receive the saved texture, held weakly so its world can be released. */
	UPROPERTY(Transient)
	TWeakObjectPtr<UCompositePassColorKeyer> Keyer;

	/** Captured media frame retained until the session is saved or cancelled. */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> CapturedTarget;
};
