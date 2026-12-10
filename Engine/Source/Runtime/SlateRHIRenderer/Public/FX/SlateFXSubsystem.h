// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "FX/SlateFXBaseSubsystem.h"

#include "SlateFXSubsystem.generated.h"

#define UE_API SLATERHIRENDERER_API

class FSlateRHIPostBufferProcessorProxy;
class UGameInstance;
class USlatePostBufferProcessor;

UCLASS(MinimalAPI, DisplayName = "Slate FX Subsystem (RHI)")
class USlateFXSubsystem : public USlateFXBaseSubsystem
{
	GENERATED_BODY()

public:

	UE_DEPRECATED(5.8, "Use the overload that takes a UGameInstance*")
	static UE_API TSharedPtr<FSlateRHIPostBufferProcessorProxy> GetPostProcessorProxy(ESlatePostRT InSlatePostBufferBit);
	static UE_API TSharedPtr<FSlateRHIPostBufferProcessorProxy> GetPostProcessorProxy(ESlatePostRT InSlatePostBufferBit, UGameInstance* InGameInstance);

	//~ Begin UObject Interface.
	UE_API virtual void BeginDestroy() override;
	//~ End UObject Interface.

	/** Get post processor proxy for a particular post buffer index, if it exists */
	UE_API TSharedPtr<FSlateRHIPostBufferProcessorProxy> GetSlatePostProcessorProxy(ESlatePostRT InPostBufferBit, UGameInstance* InGameInstance = nullptr);

	/** Get post processor for a particular post buffer index, if it exists */
	UE_API USlatePostBufferProcessor* GetSlatePostProcessor(ESlatePostRT InPostBufferBit, UGameInstance* InGameInstance = nullptr);

protected:

	virtual void OnInitProcessors(UGameInstance* InGameInstance) override;
	virtual void OnCleanupProcessors(UGameInstance* InGameInstance) override;

private:

	static TSharedPtr<FSlateRHIPostBufferProcessorProxy> CreatePostBufferProcessorProxy(TSubclassOf<USlatePostBufferProcessor> PostProcessorClass);

	/** Per-game-instance map of post buffer processor renderthread proxies */
	TMap<TObjectPtr<UGameInstance>, TMap<ESlatePostRT, TSharedPtr<FSlateRHIPostBufferProcessorProxy>>> SlatePostBufferProcessorProxies;
};

#undef UE_API
