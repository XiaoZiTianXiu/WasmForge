// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/EventSourceUtils.h"
#include "Misc/ScopeRWLock.h"

namespace detail
{
	FCaptureEventSourceBase::~FCaptureEventSourceBase() = default;

	TArray<FString> FCaptureEventSourceBase::GetAvailableEvents() const
	{
		TArray<FString> Keys;
		FRWScopeLock Guard(HandlersLock, FRWScopeLockType::SLT_ReadOnly);
		EventToHandlersMap.GetKeys(Keys);
		return Keys;
	}

	void FCaptureEventSourceBase::SubscribeToEvent(const FString& InEventName, FCaptureEventHandler InHandler)
	{
		FRWScopeLock Guard(HandlersLock, FRWScopeLockType::SLT_Write);
		FHandlers* Handlers = EventToHandlersMap.Find(InEventName);
		check(Handlers != nullptr);
		Handlers->AddLambda(MoveTemp(InHandler));
	}

	void FCaptureEventSourceBase::UnsubscribeAll()
	{
		FRWScopeLock Guard(HandlersLock, FRWScopeLockType::SLT_Write);
		for (TPair<FString, FHandlers>& EventHandlersPair : EventToHandlersMap)
		{
			EventHandlersPair.Value.Clear();
		}
	}

	void FCaptureEventSourceBase::RegisterEvent(const FString& InEventName)
	{
		FRWScopeLock Guard(HandlersLock, FRWScopeLockType::SLT_Write);
		check(EventToHandlersMap.Find(InEventName) == nullptr);
		EventToHandlersMap.Add({ InEventName, FHandlers{} });
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	void FCaptureEventSourceBase::PublishEventInternal(TSharedPtr<const FCaptureEvent> InEvent) const
	{
		FRWScopeLock Guard(HandlersLock, FRWScopeLockType::SLT_ReadOnly);
		const FHandlers* Handlers = EventToHandlersMap.Find(InEvent->GetName());
		check(Handlers != nullptr);
		Handlers->Broadcast(InEvent);
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}