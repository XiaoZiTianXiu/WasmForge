// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/TaskGraphInterfaces.h"
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"

class FMarkActorRenderStateDirtyTask
{
public:
	explicit FMarkActorRenderStateDirtyTask(UActorComponent* InActorComponent)
		: ActorComponent(InActorComponent)
	{
	}

	void DoTask(ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent)
	{
		if (UActorComponent* AC = ActorComponent.Get())
		{
			AC->MarkRenderStateDirty();
		}
	}

public:

	TWeakObjectPtr<UActorComponent> ActorComponent;

	static ESubsequentsMode::Type	GetSubsequentsMode() { return ESubsequentsMode::TrackSubsequents; }
	ENamedThreads::Type				GetDesiredThread() { return ENamedThreads::GameThread; }
	inline TStatId				GetStatId() const { return TStatId(); }
};