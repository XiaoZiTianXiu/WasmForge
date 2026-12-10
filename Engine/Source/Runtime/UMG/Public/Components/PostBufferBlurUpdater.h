// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Misc/Attribute.h"
#include "Widgets/SWidget.h"
#include "Components/PostBufferUpdate.h"
#include "Rendering/SlateRendererTypes.h"
#include "Slate/SPostBufferUpdate.h"

#include "PostBufferBlurUpdater.generated.h"

/**
 * Processor updater that sets the blur strength for a blur processor intra-frame on the renderthread
 */
UCLASS(NotBlueprintable, MinimalAPI)
class UPostBufferBlurUpdater : public USlatePostBufferProcessorUpdater
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = "GaussianBlur")
	float GaussianBlurStrength = 10;

public:
	virtual TSharedPtr<FSlatePostProcessorUpdaterProxy > GetRenderThreadProxy() const override;
};

/**
 * Renderthread proxy for the blur processor updater
 */
class FPostBufferBlurUpdaterProxy : public FSlatePostProcessorUpdaterProxy 
{
public:

	/** Blur strength that will be copied over to the processor mid-frame */
	float GaussianBlurStrength_RenderThread = 10;

	virtual void UpdateProcessor_RenderThread(TSharedPtr<FSlateRHIPostBufferProcessorProxy>) const override;
};