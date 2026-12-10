// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasAskAssistantWatcher.h"

#include "AIAssistantInstance.h"
#include "UObject/StrongObjectPtr.h"

UUnrealCanvasAskAssistantWatcher* UUnrealCanvasAskAssistantWatcher::Get()
{
	// Rooted for the process lifetime so the dynamic-delegate binding stays live.
	static TStrongObjectPtr<UUnrealCanvasAskAssistantWatcher> Singleton;
	if (!Singleton.IsValid())
	{
		UUnrealCanvasAskAssistantWatcher* Watcher = NewObject<UUnrealCanvasAskAssistantWatcher>();
		// OnConversationUpdated is a dynamic multicast, so it needs a UFUNCTION
		// target. Get() also ensures the assistant singleton exists to bind to.
		UAIAssistantInstance::Get()->OnConversationUpdated.AddDynamic(
			Watcher, &UUnrealCanvasAskAssistantWatcher::HandleConversationUpdated);
		Singleton.Reset(Watcher);
	}
	return Singleton.Get();
}

bool UUnrealCanvasAskAssistantWatcher::IsGenerating(const FString& ConversationId) const
{
	return !ConversationId.IsEmpty() && GeneratingIds.Contains(ConversationId);
}

bool UUnrealCanvasAskAssistantWatcher::IsBusy() const
{
	// Best-effort: GeneratingIds only reflects OnConversationUpdated events seen
	// since this watcher bound (lazily, on first Get()). A conversation already
	// generating before that first bind — e.g. started directly in the assistant
	// panel — was never observed and so reads as not-busy here. AIAssistant
	// exposes no synchronous, panel-inclusive generation-state query to seed from
	// at bind time.
	return GeneratingIds.Num() > 0;
}

void UUnrealCanvasAskAssistantWatcher::HandleConversationUpdated(
	const FString& ConversationId, EAIAssistantConversationUpdateType UpdateType)
{
	switch (UpdateType)
	{
	case EAIAssistantConversationUpdateType::Started:
		GeneratingIds.Add(ConversationId);
		break;
	case EAIAssistantConversationUpdateType::Complete:
	case EAIAssistantConversationUpdateType::Stopped:
		GeneratingIds.Remove(ConversationId);
		break;
	default:
		break;
	}
}
