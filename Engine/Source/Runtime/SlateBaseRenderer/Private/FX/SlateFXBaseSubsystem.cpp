// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FX/SlateFXBaseSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SlateFXBaseSubsystem)

PRAGMA_DISABLE_DEPRECATION_WARNINGS
USlatePostBufferProcessor* USlateFXBaseSubsystem::GetPostProcessor(ESlatePostRT InSlatePostBufferBit)
{
	return GetPostProcessor(InSlatePostBufferBit, nullptr);
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

USlatePostBufferProcessor* USlateFXBaseSubsystem::GetPostProcessor(ESlatePostRT InSlatePostBufferBit, UGameInstance* InGameInstance)
{
	if (GEngine)
	{
		if (USlateFXBaseSubsystem* SlateFXSubsystem = GEngine->GetEngineSubsystem<USlateFXBaseSubsystem>())
		{
			return SlateFXSubsystem->GetSlatePostProcessor(InSlatePostBufferBit, InGameInstance);
		}
	}

	return nullptr;
}

bool USlateFXBaseSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	TArray<UClass*> ChildClasses;
	GetDerivedClasses(GetClass(), ChildClasses, false);

	// Only create an instance if there is no override implementation defined elsewhere
	return ChildClasses.Num() == 0;
}

void USlateFXBaseSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FWorldDelegates::OnPreWorldInitialization.AddUObject(this, &USlateFXBaseSubsystem::OnPreWorldInitialization);
	FWorldDelegates::OnPostWorldCleanup.AddUObject(this, &USlateFXBaseSubsystem::OnPostWorldCleanup);
}

void USlateFXBaseSubsystem::Deinitialize()
{
	SlatePostBufferProcessors.Empty();

	FWorldDelegates::OnPreWorldInitialization.RemoveAll(this);
	FWorldDelegates::OnPostWorldCleanup.RemoveAll(this);

	Super::Deinitialize();
}

USlatePostBufferProcessor* USlateFXBaseSubsystem::GetSlatePostProcessor(ESlatePostRT InPostBufferBit, UGameInstance* InGameInstance)
{
	if (InGameInstance)
	{
		if (FSlatePostBufferProcessorSet* Set = SlatePostBufferProcessors.Find(InGameInstance))
		{
			if (TObjectPtr<USlatePostBufferProcessor>* Processor = Set->Processors.Find(InPostBufferBit))
			{
				return *Processor;
			}
		}
	}
	else
	{
		for (auto& [Key, Set] : SlatePostBufferProcessors)
		{
			if (TObjectPtr<USlatePostBufferProcessor>* Processor = Set.Processors.Find(InPostBufferBit))
			{
				return *Processor;
			}
		}
	}

	return nullptr;
}

void USlateFXBaseSubsystem::OnPreWorldInitialization(UWorld* World, const UWorld::InitializationValues IVS)
{
	if (World && World->WorldType == EWorldType::EditorPreview)
	{
		return;
	}

	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	SlatePostBufferProcessors.Remove(GameInstance);
	OnInitProcessors(GameInstance);
}

void USlateFXBaseSubsystem::OnPostWorldCleanup(UWorld* World, bool SessionEnded, bool bCleanupResources)
{
	if (World && World->WorldType == EWorldType::EditorPreview)
	{
		return;
	}

	UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	SlatePostBufferProcessors.Remove(GameInstance);
	OnCleanupProcessors(GameInstance);
}
