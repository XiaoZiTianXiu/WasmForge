// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestLiveEvents.h"

TUniquePtr<FModularTestLiveEvents> FModularTestLiveEvents::Instance;

FModularTestLiveEvents& FModularTestLiveEvents::Get()
{
	check(IsInGameThread());

	if (!Instance.IsValid())
	{
		Instance = MakeUnique<FModularTestLiveEvents>();
	}

	return *Instance;
}

void FModularTestLiveEvents::Shutdown()
{
	Instance.Reset();
}

void FModularTestLiveEvents::EmitPhaseEvent(const FModularTestPhaseEvent& Event)
{
	check(IsInGameThread());

	switch (Event.Type)
	{
	case EModularTestPhaseEventType::PhaseStarted:
		ActivePhaseDisplayName = Event.PhaseDisplayName;
		ActivePluginName = Event.PluginName;
		ActiveBucketKey = Event.BucketKey;
		ActiveSuiteDisplayName = Event.SuiteDisplayName;
		break;

	// RunStarted clears as well: an abnormally ended prior run must not leak its context into the new one.
	case EModularTestPhaseEventType::RunStarted:
	case EModularTestPhaseEventType::PhaseCompleted:
	case EModularTestPhaseEventType::RunCompleted:
		ActivePhaseDisplayName.Reset();
		ActivePluginName.Reset();
		ActiveBucketKey.Reset();
		ActiveSuiteDisplayName.Reset();
		break;

	default:
		break;
	}

	OnPhaseEvent.Broadcast(Event);
}

void FModularTestLiveEvents::EmitMilestone(const FString& MilestoneText, double DurationSeconds)
{
	FModularTestPhaseEvent Event;
	Event.Type = EModularTestPhaseEventType::Milestone;
	Event.PhaseDisplayName = ActivePhaseDisplayName;
	Event.PluginName = ActivePluginName;
	Event.BucketKey = ActiveBucketKey;
	Event.SuiteDisplayName = ActiveSuiteDisplayName;
	Event.MilestoneText = MilestoneText;
	Event.DurationSeconds = DurationSeconds;

	EmitPhaseEvent(Event);
}
