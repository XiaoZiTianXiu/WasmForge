// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/EngineSubsystem.h"
#include "Engine/World.h"
#include "Rendering/SlateRendererTypes.h"

#include "SlateFXBaseSubsystem.generated.h"

#define UE_API SLATEBASERENDERER_API

class UGameInstance;
class USlatePostBufferProcessor;

/** Per-game-instance set of post buffer processors */
USTRUCT()
struct FSlatePostBufferProcessorSet
{
	GENERATED_BODY()

	/** Map of post RT buffer index to buffer processors */
	UPROPERTY(Transient)
	TMap<ESlatePostRT, TObjectPtr<USlatePostBufferProcessor>> Processors;
};

UCLASS(MinimalAPI, DisplayName = "Slate FX Subsystem")
class USlateFXBaseSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:

	UE_DEPRECATED(5.8, "Use the overload that takes a UGameInstance*")
	static UE_API USlatePostBufferProcessor* GetPostProcessor(ESlatePostRT InSlatePostBufferBit);
	static UE_API USlatePostBufferProcessor* GetPostProcessor(ESlatePostRT InSlatePostBufferBit, UGameInstance* InGameInstance);

	//~Begin UEngineSubsystem Interface
	UE_API virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	//~End UEngineSubsystem Interface

	/** Get post processor for a particular post buffer index, if it exists */
	UFUNCTION(BlueprintCallable, Category = "SlateFX")
	UE_API USlatePostBufferProcessor* GetSlatePostProcessor(ESlatePostRT InPostBufferBit, UGameInstance* InGameInstance = nullptr);

protected:

	/** Called during world initialization to allow subclasses to populate the processor set for the given game instance */
	virtual void OnInitProcessors(UGameInstance* InGameInstance) {}

	/** Called during world cleanup to allow subclasses to release renderer-specific resources for the given game instance */
	virtual void OnCleanupProcessors(UGameInstance* InGameInstance) {}

	/** Per-game-instance map of post buffer processors */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UGameInstance>, FSlatePostBufferProcessorSet> SlatePostBufferProcessors;

private:

	/** Callback to create processors on world init */
	void OnPreWorldInitialization(UWorld* World, const UWorld::InitializationValues IVS);

	/** Callback to remove processors on world cleanup */
	void OnPostWorldCleanup(UWorld* World, bool SessionEnded, bool bCleanupResources);
};

#undef UE_API
