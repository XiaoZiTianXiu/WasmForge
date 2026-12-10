// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterScriptTypes.h"

#include "Async/Async.h"
#include "IDisplayCluster.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"


void UDisplayClusterClusterEventReceiver::PostInitProperties()
{
	Super::PostInitProperties();

	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) || !IDisplayCluster::IsAvailable())
	{
		return;
	}

	if (IDisplayClusterClusterManager* const ClusterMgr = IDisplayCluster::Get().GetClusterMgr())
	{
		JsonListener = FOnClusterEventJsonListener::CreateUObject(this, &UDisplayClusterClusterEventReceiver::HandleClusterEventJson);
		BinaryListener = FOnClusterEventBinaryListener::CreateUObject(this, &UDisplayClusterClusterEventReceiver::HandleClusterEventBinary);

		ClusterMgr->AddClusterEventJsonListener(JsonListener);
		ClusterMgr->AddClusterEventBinaryListener(BinaryListener);
		bListening = true;
	}
}

void UDisplayClusterClusterEventReceiver::BeginDestroy()
{
	if (bListening && IDisplayCluster::IsAvailable())
	{
		if (IDisplayClusterClusterManager* const ClusterMgr = IDisplayCluster::Get().GetClusterMgr())
		{
			ClusterMgr->RemoveClusterEventJsonListener(JsonListener);
			ClusterMgr->RemoveClusterEventBinaryListener(BinaryListener);
		}
	}

	bListening = false;

	Super::BeginDestroy();
}

void UDisplayClusterClusterEventReceiver::HandleClusterEventJson(const FDisplayClusterClusterEventJson& Event)
{
	if (!IsInGameThread())
	{
		AsyncTask(ENamedThreads::GameThread, [WeakThis = TWeakObjectPtr<UDisplayClusterClusterEventReceiver>(this), Event]()
		{
			if (UDisplayClusterClusterEventReceiver* const This = WeakThis.Get())
			{
				This->HandleClusterEventJson(Event);
			}
		});
		return;
	}

	// A bound callback may drop the last reference to this receiver and collect garbage; keep it alive while broadcasting
	const TStrongObjectPtr<UDisplayClusterClusterEventReceiver> KeepAlive(this);
	OnClusterEventJson.Broadcast(Event);
}

void UDisplayClusterClusterEventReceiver::HandleClusterEventBinary(const FDisplayClusterClusterEventBinary& Event)
{
	if (!IsInGameThread())
	{
		AsyncTask(ENamedThreads::GameThread, [WeakThis = TWeakObjectPtr<UDisplayClusterClusterEventReceiver>(this), Event]()
		{
			if (UDisplayClusterClusterEventReceiver* const This = WeakThis.Get())
			{
				This->HandleClusterEventBinary(Event);
			}
		});
		return;
	}

	// A bound callback may drop the last reference to this receiver and collect garbage; keep it alive while broadcasting
	const TStrongObjectPtr<UDisplayClusterClusterEventReceiver> KeepAlive(this);
	OnClusterEventBinary.Broadcast(Event);
}
