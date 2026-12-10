// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FX/SlateFXSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "FX/SlatePostBufferBlur.h"
#include "FX/SlateRHIPostBufferBlur.h"
#include "FX/SlateRHIPostBufferProcessor.h"
#include "SlateRHIRendererSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SlateFXSubsystem)

PRAGMA_DISABLE_DEPRECATION_WARNINGS
TSharedPtr<FSlateRHIPostBufferProcessorProxy> USlateFXSubsystem::GetPostProcessorProxy(ESlatePostRT InSlatePostBufferBit)
{
	return GetPostProcessorProxy(InSlatePostBufferBit, nullptr);
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

TSharedPtr<FSlateRHIPostBufferProcessorProxy> USlateFXSubsystem::GetPostProcessorProxy(ESlatePostRT InSlatePostBufferBit, UGameInstance* InGameInstance)
{
	if (GEngine)
	{
		if (USlateFXSubsystem* SlateFXSubsystem = GEngine->GetEngineSubsystem<USlateFXSubsystem>())
		{
			return SlateFXSubsystem->GetSlatePostProcessorProxy(InSlatePostBufferBit, InGameInstance);
		}
	}

	return nullptr;
}

void USlateFXSubsystem::BeginDestroy()
{
	// Flush rendering commands since this subsystem can be used in render thread
	FlushRenderingCommands();

	Super::BeginDestroy();
}

TSharedPtr<FSlateRHIPostBufferProcessorProxy> USlateFXSubsystem::GetSlatePostProcessorProxy(ESlatePostRT InPostBufferBit, UGameInstance* InGameInstance)
{
	if (InGameInstance)
	{
		if (TMap<ESlatePostRT, TSharedPtr<FSlateRHIPostBufferProcessorProxy>>* Proxies = SlatePostBufferProcessorProxies.Find(InGameInstance))
		{
			if (TSharedPtr<FSlateRHIPostBufferProcessorProxy>* Proxy = Proxies->Find(InPostBufferBit))
			{
				return *Proxy;
			}
		}
	}
	else
	{
		for (auto& [Key, Proxies] : SlatePostBufferProcessorProxies)
		{
			if (TSharedPtr<FSlateRHIPostBufferProcessorProxy>* Proxy = Proxies.Find(InPostBufferBit))
			{
				return *Proxy;
			}
		}
	}

	return nullptr;
}

USlatePostBufferProcessor* USlateFXSubsystem::GetSlatePostProcessor(ESlatePostRT InPostBufferBit, UGameInstance* InGameInstance)
{
	return Super::GetSlatePostProcessor(InPostBufferBit, InGameInstance);
}

TSharedPtr<FSlateRHIPostBufferProcessorProxy> USlateFXSubsystem::CreatePostBufferProcessorProxy(TSubclassOf<USlatePostBufferProcessor> PostProcessorClass)
{
	if (PostProcessorClass)
	{
		if (PostProcessorClass->IsChildOf(USlatePostBufferBlur::StaticClass()))
		{
			return MakeShared<FSlatePostBufferBlurProxy>();
		}
		//Add other processor proxy here.

		UE_LOGF(LogSlate, Warning, "Failed to create FSlateRHIPostBufferProcessorProxy for USlatePostBufferProcessor %ls", *(PostProcessorClass.Get()->GetName()));
	}
	else
	{
		UE_LOGF(LogSlate, Warning, "Failed to create FSlateRHIPostBufferProcessorProxy for an invalid USlatePostBufferProcessor");
	}

	return TSharedPtr<FSlateRHIPostBufferProcessorProxy>();
}

void USlateFXSubsystem::OnInitProcessors(UGameInstance* InGameInstance)
{
	SlatePostBufferProcessorProxies.Remove(InGameInstance);

	if (const USlateRHIRendererSettings* SlateRendererSettings = USlateRHIRendererSettings::Get())
	{
		FSlatePostBufferProcessorSet& ProcessorSet = SlatePostBufferProcessors.FindOrAdd(InGameInstance);
		TMap<ESlatePostRT, TSharedPtr<FSlateRHIPostBufferProcessorProxy>>& ProxyMap = SlatePostBufferProcessorProxies.FindOrAdd(InGameInstance);

		for (ESlatePostRT SlatePostBufferBit : TEnumRange<ESlatePostRT>())
		{
			const FSlatePostSettings& PostSetting = SlateRendererSettings->GetSlatePostSetting(SlatePostBufferBit);
			if (PostSetting.bEnabled && PostSetting.PostProcessorClass)
			{
				if (TObjectPtr<USlatePostBufferProcessor> BufferProcessor = NewObject<USlatePostBufferProcessor>(this, PostSetting.PostProcessorClass))
				{
					TSharedPtr<FSlateRHIPostBufferProcessorProxy> PostProcessorProxy = CreatePostBufferProcessorProxy(PostSetting.PostProcessorClass);
					if (ensure(PostProcessorProxy))
					{
						BufferProcessor->SetRenderThreadProxy(PostProcessorProxy);
						PostProcessorProxy->SetOwningProcessorObject(BufferProcessor);
						ProcessorSet.Processors.Add(SlatePostBufferBit, BufferProcessor);
						ProxyMap.Add(SlatePostBufferBit, PostProcessorProxy);
						PostProcessorProxy->OnUpdateValuesRenderThread();
					}
				}
			}
		}
	}
}

void USlateFXSubsystem::OnCleanupProcessors(UGameInstance* InGameInstance)
{
	SlatePostBufferProcessorProxies.Remove(InGameInstance);
}
