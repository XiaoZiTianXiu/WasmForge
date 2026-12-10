// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterScriptSession.h"

#include "Cluster/IDisplayClusterClusterManager.h"
#include "IDisplayCluster.h"
#include "IDisplayClusterCallbacks.h"
#include "Misc/DisplayClusterLog.h"


const FName FDisplayClusterScriptSession::ClusterValuesStateName = TEXT("nDisplay.Script.ClusterValues");

FDisplayClusterScriptSession& FDisplayClusterScriptSession::Get()
{
	static FDisplayClusterScriptSession Instance;
	return Instance;
}

void FDisplayClusterScriptSession::Initialize(IDisplayClusterCallbacks& Callbacks)
{
	StartSessionHandle = Callbacks.OnDisplayClusterStartSession().AddRaw(this, &FDisplayClusterScriptSession::OnStartSession);
	EndSessionHandle = Callbacks.OnDisplayClusterEndSession().AddRaw(this, &FDisplayClusterScriptSession::OnEndSession);
}

void FDisplayClusterScriptSession::Shutdown(IDisplayClusterCallbacks& Callbacks)
{
	Callbacks.OnDisplayClusterStartSession().Remove(StartSessionHandle);
	Callbacks.OnDisplayClusterEndSession().Remove(EndSessionHandle);
	StartSessionHandle.Reset();
	EndSessionHandle.Reset();

	OnEndSession();
}

bool FDisplayClusterScriptSession::IsInClusterSession()
{
	return IDisplayCluster::IsAvailable()
		&& IDisplayCluster::Get().GetOperationMode() == EDisplayClusterOperationMode::Cluster
		&& IDisplayCluster::Get().GetClusterMgr() != nullptr;
}

void FDisplayClusterScriptSession::OnStartSession()
{
	if (!IsInClusterSession())
	{
		return;
	}

	// Every node registers the state at session start, so values set by the primary at any time reach every node
	ClusterValues = FClusterValuesState::Create(ClusterValuesStateName);
	if (!ClusterValues.IsValid())
	{
		UE_LOGF(LogDisplayClusterBlueprint, Warning, "Couldn't register the custom state '%ls'; cluster values are unavailable", *ClusterValuesStateName.ToString());
	}

	PendingClusterValues.Reset();
	PendingClusterValuesFrame = MAX_uint64;

	LastReplicatedClusterValues.Reset();
	bWasPrimary = IDisplayCluster::Get().GetClusterMgr()->IsPrimary();
	StartFrameHandle = IDisplayCluster::Get().GetCallbacks().OnDisplayClusterStartFrame().AddRaw(this, &FDisplayClusterScriptSession::OnStartFrame);
	PreTickHandle = IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPreTick().AddRaw(this, &FDisplayClusterScriptSession::OnPreTick);
}

void FDisplayClusterScriptSession::OnStartFrame(uint64 FrameNum)
{
	IDisplayClusterClusterManager* const ClusterMgr = IsInClusterSession() ? IDisplayCluster::Get().GetClusterMgr() : nullptr;
	if (!ClusterValues.IsValid() || ClusterMgr == nullptr)
	{
		return;
	}

	// The states sync after this, in PreTick, where a primary node advances to its next-frame values. The values kept
	// right after the last sync are the newest ones a secondary node received.
	const bool bIsPrimary = ClusterMgr->IsPrimary();
	if (bIsPrimary && !bWasPrimary)
	{
		ClusterValues->SetData(LastReplicatedClusterValues);
	}

	bWasPrimary = bIsPrimary;
}

void FDisplayClusterScriptSession::OnPreTick()
{
	IDisplayClusterClusterManager* const ClusterMgr = IsInClusterSession() ? IDisplayCluster::Get().GetClusterMgr() : nullptr;
	if (ClusterValues.IsValid() && ClusterMgr && !ClusterMgr->IsPrimary())
	{
		LastReplicatedClusterValues = ClusterValues->GetData();
	}
}

void FDisplayClusterScriptSession::OnEndSession()
{
	if (StartFrameHandle.IsValid() || PreTickHandle.IsValid())
	{
		if (IDisplayCluster::IsAvailable())
		{
			IDisplayCluster::Get().GetCallbacks().OnDisplayClusterStartFrame().Remove(StartFrameHandle);
			IDisplayCluster::Get().GetCallbacks().OnDisplayClusterPreTick().Remove(PreTickHandle);
		}
		StartFrameHandle.Reset();
		PreTickHandle.Reset();
	}

	if (ClusterValues.IsValid())
	{
		if (IDisplayCluster::IsAvailable())
		{
			if (IDisplayClusterClusterManager* const ClusterMgr = IDisplayCluster::Get().GetClusterMgr())
			{
				ClusterMgr->UnregisterCustomState(ClusterValuesStateName);
			}
		}

		ClusterValues.Reset();
	}

	PendingClusterValues.Reset();
	PendingClusterValuesFrame = MAX_uint64;
	LastReplicatedClusterValues.Reset();
}

TMap<FString, FString> FDisplayClusterScriptSession::GetClusterValues() const
{
	if (!ClusterValues.IsValid())
	{
		return {};
	}

	return ClusterValues->GetData();
}

bool FDisplayClusterScriptSession::SetClusterValue(const FString& Key, const FString& Value, bool bRemove)
{
	check(IsInGameThread());

	IDisplayClusterClusterManager* const ClusterMgr = IsInClusterSession() ? IDisplayCluster::Get().GetClusterMgr() : nullptr;
	if (!ClusterValues.IsValid() || ClusterMgr == nullptr || !ClusterMgr->IsPrimary())
	{
		return false;
	}

	// The state takes the whole map. Start from the replicated values once per frame, so several changes in a frame
	// all apply, and a node that became primary after a failover keeps the values of the previous primary.
	if (PendingClusterValuesFrame != GFrameCounter)
	{
		PendingClusterValues = ClusterValues->GetData();
		PendingClusterValuesFrame = GFrameCounter;
	}

	if (bRemove)
	{
		PendingClusterValues.Remove(Key);
	}
	else
	{
		PendingClusterValues.Emplace(Key, Value);
	}

	ClusterValues->SetData(PendingClusterValues);
	return true;
}
