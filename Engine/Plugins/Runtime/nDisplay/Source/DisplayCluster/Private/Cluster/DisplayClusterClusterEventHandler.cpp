// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cluster/DisplayClusterClusterEventHandler.h"

#include "Cluster/DisplayClusterSystemEvents.h"
#include "Cluster/IDisplayClusterClusterManager.h"
#include "IDisplayCluster.h"

#include "Misc/DisplayClusterAppExit.h"
#include "Misc/DisplayClusterConsoleExec.h"
#include "Misc/DisplayClusterLog.h"
#include "Misc/DisplayClusterStrings.h"


namespace UE::DisplayCluster::SystemEvents
{
	namespace Private
	{
		FDisplayClusterClusterEventJson MakeSystemEvent(const TCHAR* Name, const TArray<FString>& TargetNodes)
		{
			FDisplayClusterClusterEventJson Event;
			Event.bIsSystemEvent = true;
			// Several commands in one frame must all run
			Event.bShouldDiscardOnRepeat = false;
			Event.Category = DisplayClusterStrings::cluster_events::EventCategory;
			Event.Type = DisplayClusterStrings::cluster_events::EventType;
			Event.Name = Name;

			if (!TargetNodes.IsEmpty())
			{
				Event.Parameters.Emplace(DisplayClusterStrings::cluster_events::ParamTargetNodes, FString::Join(TargetNodes, DisplayClusterStrings::common::ArrayValSeparator));
			}

			return Event;
		}
	}

	FDisplayClusterClusterEventJson MakeConsoleExecEvent(const FString& Command, const FString& Executor, const TArray<FString>& TargetNodes)
	{
		FDisplayClusterClusterEventJson Event = Private::MakeSystemEvent(DisplayClusterStrings::cluster_events::EvtConsoleExecName, TargetNodes);
		Event.Parameters.Emplace(DisplayClusterStrings::cluster_events::ParamExecString, Command);
		if (!Executor.IsEmpty())
		{
			Event.Parameters.Emplace(DisplayClusterStrings::cluster_events::ParamExecutor, Executor);
		}

		return Event;
	}

	FDisplayClusterClusterEventJson MakeQuitEvent(const TArray<FString>& TargetNodes)
	{
		return Private::MakeSystemEvent(DisplayClusterStrings::cluster_events::EvtQuitName, TargetNodes);
	}

	bool IsEventForNode(const FDisplayClusterClusterEventJson& Event, const FString& NodeId)
	{
		const FString* const TargetNodes = Event.Parameters.Find(DisplayClusterStrings::cluster_events::ParamTargetNodes);
		if (TargetNodes == nullptr || TargetNodes->TrimStartAndEnd().IsEmpty())
		{
			return true;
		}

		TArray<FString> NodeIds;
		TargetNodes->ParseIntoArray(NodeIds, DisplayClusterStrings::common::ArrayValSeparator, true);
		for (const FString& TargetNode : NodeIds)
		{
			if (TargetNode.TrimStartAndEnd().Equals(NodeId, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}

		return false;
	}

	bool HandleSystemEvent(const FDisplayClusterClusterEventJson& Event, const FString& NodeId)
	{
		// Filter system events only
		if (!Event.bIsSystemEvent)
		{
			return false;
		}

		// Filter those events we're interested in
		if (!Event.Category.Equals(DisplayClusterStrings::cluster_events::EventCategory, ESearchCase::IgnoreCase) ||
			!Event.Type.Equals(DisplayClusterStrings::cluster_events::EventType, ESearchCase::IgnoreCase))
		{
			return false;
		}

		// Events addressed to other nodes
		if (!IsEventForNode(Event, NodeId))
		{
			UE_LOGF(LogDisplayClusterCluster, Verbose, "Ignoring system event '%ls': it targets other nodes", *Event.Name);
			return false;
		}

		if (Event.Name.Equals(DisplayClusterStrings::cluster_events::EvtQuitName, ESearchCase::IgnoreCase))
		{
			// QUIT event
			FDisplayClusterAppExit::ExitApplication(FString("QUIT requested on a system cluster event"));
			return true;
		}
		else if (Event.Name.Equals(DisplayClusterStrings::cluster_events::EvtConsoleExecName, ESearchCase::IgnoreCase))
		{
			// Console command event
			FDisplayClusterConsoleExec::Exec(Event);
			return true;
		}

		return false;
	}
}


FDisplayClusterClusterEventHandler::FDisplayClusterClusterEventHandler()
{
	ListenerDelegate = FOnClusterEventJsonListener::CreateRaw(this, &FDisplayClusterClusterEventHandler::HandleClusterEvent);
}

void FDisplayClusterClusterEventHandler::HandleClusterEvent(const FDisplayClusterClusterEventJson& InEvent)
{
	const IDisplayClusterClusterManager* const ClusterMgr = IDisplayCluster::IsAvailable() ? IDisplayCluster::Get().GetClusterMgr() : nullptr;
	const FString NodeId = ClusterMgr ? ClusterMgr->GetNodeId() : FString();

	UE::DisplayCluster::SystemEvents::HandleSystemEvent(InEvent, NodeId);
}
