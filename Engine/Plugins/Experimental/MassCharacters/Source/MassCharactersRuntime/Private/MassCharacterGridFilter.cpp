// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterGridFilter.h"
#include "MassCharacterSubsystem.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "Iris/ReplicationSystem/Filtering/NetObjectGridFilter.h"
#include "Iris/Core/IrisProfiler.h"
#include "Iris/ReplicationSystem/NetRefHandle.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "Net/Core/NetBitArray.h"
#include "Net/Iris/ReplicationSystem/EngineReplicationBridge.h"

const FName UMassCharacterGridFilter::Name("MassCharacterGrid");

void UMassCharacterGridFilter::SetReplicatedToConnection(UE::Net::FNetRefHandle RefHandle, uint32 ConnectionId, bool bIsReplicated)
{
	if (ConnectionId >= static_cast<uint32>(PerConnectionReplicationInfo.Num()))
	{
		ensureMsgf(false, TEXT("UMassCharacterGridFilter::SetReplicatedToConnection received invalid ConnectionId:%u | Max:%u"),
			ConnectionId, PerConnectionReplicationInfo.Num());
		return;
	}
	FPerConnectionReplicationInfo& ConnectionReplicationInfo = PerConnectionReplicationInfo[ConnectionId];

	const uint32 ObjectIndex = GetObjectIndex(RefHandle);
	if (ObjectIndex >= ConnectionReplicationInfo.ReplicatedObjects.GetNumBits())
	{
		ensureMsgf(false,
			TEXT("UMassCharacterGridFilter::SetReplicatedToConnection. ObjectIndex=%u is greater than numbits available (%u) for ConnectionId=%u"),
			ObjectIndex, ConnectionReplicationInfo.ReplicatedObjects.GetNumBits(), ConnectionId);
		return;
	}

	ConnectionReplicationInfo.ReplicatedObjects.SetBitValue(ObjectIndex, bIsReplicated);
}

void UMassCharacterGridFilter::OnInit(const FNetObjectFilterInitParams& NetObjectFilterInitParams)
{
	Super::OnInit(NetObjectFilterInitParams);
	
	CurrentMaxInternalIndex = NetObjectFilterInitParams.CurrentMaxInternalIndex;
	PerConnectionReplicationInfo.SetNum(NetObjectFilterInitParams.MaxConnectionCount + 1);

	ReplicationSystem = NetObjectFilterInitParams.ReplicationSystem;
}

void UMassCharacterGridFilter::OnMaxInternalNetRefIndexIncreased(uint32 NewMaxInternalIndex)
{
	Super::OnMaxInternalNetRefIndexIncreased(NewMaxInternalIndex);
	
	CurrentMaxInternalIndex = NewMaxInternalIndex;
	for (FPerConnectionReplicationInfo& ConnectionReplicationInfo : PerConnectionReplicationInfo)
	{
		if (ConnectionReplicationInfo.bIsValid)
		{
			ConnectionReplicationInfo.ReplicatedObjects.SetNumBits(CurrentMaxInternalIndex);
		}
	}
}

void UMassCharacterGridFilter::AddConnection(uint32 ConnectionId)
{
	Super::AddConnection(ConnectionId);

	checkSlow(static_cast<int32>(ConnectionId) < PerConnectionReplicationInfo.Num());
	FPerConnectionReplicationInfo& ConnInfo = PerConnectionReplicationInfo[ConnectionId];
	ConnInfo.bIsValid = true;
	ConnInfo.ReplicatedObjects.Init(CurrentMaxInternalIndex);
}

void UMassCharacterGridFilter::RemoveConnection(uint32 ConnectionId)
{
	checkSlow(static_cast<int32>(ConnectionId) < PerConnectionReplicationInfo.Num());
	PerConnectionReplicationInfo[ConnectionId].Reset();
	
	Super::RemoveConnection(ConnectionId);
}

void UMassCharacterGridFilter::Filter(FNetObjectFilteringParams& NetObjectFilteringParams)
{
	// Apply base filter
	Super::Filter(NetObjectFilteringParams);

	IRIS_PROFILER_SCOPE(UMassCharacterGridFilter_Filter);

	ApplyPendingReplicationUpdates();

	// Further filter based on replication list
	checkSlow(static_cast<int32>(NetObjectFilteringParams.ConnectionId) < PerConnectionReplicationInfo.Num());
	const FPerConnectionReplicationInfo& ConnectionInfo = PerConnectionReplicationInfo[NetObjectFilteringParams.ConnectionId];
	if (ensureMsgf(ConnectionInfo.ReplicatedObjects.GetNumBits() == GetFilteredObjects().GetNumBits(), TEXT(
		"Mismatching BitArrays. ReplicatedObjects=%u != FilteredObjects=%u"), ConnectionInfo.ReplicatedObjects.GetNumBits(), GetFilteredObjects().GetNumBits()))
	{
		// Apply list of replicated characters
		NetObjectFilteringParams.OutAllowedObjects.Combine(UE::Net::MakeNetBitArrayView(ConnectionInfo.ReplicatedObjects),
			UE::Net::FNetBitArrayView::AndOp);
	}
}

void UMassCharacterGridFilter::ApplyPendingReplicationUpdates()
{
	if (!IsValid(CharacterSubsystem))
	{
		UEngineReplicationBridge* ReplicationBridge = ReplicationSystem->GetReplicationBridgeAs<UEngineReplicationBridge>();
		UNetDriver* NetDriver = ReplicationBridge->GetNetDriver();
		if (UWorld* World =	NetDriver->GetWorld())
		{
			CharacterSubsystem = World->GetSubsystem<UMassCharacterSubsystem>();
		}
	}
	if (!IsValid(CharacterSubsystem))
	{
		return;
	}
	
	const TArray<UMassCharacterSubsystem::FPawnReplicationUpdateInfo>& PendingUpdates = CharacterSubsystem->GetPendingPawnReplicationUpdateInfos();
	if (PendingUpdates.Num() == 0)
	{
		return;
	}

	for (const UMassCharacterSubsystem::FPawnReplicationUpdateInfo& UpdateInfo : PendingUpdates)
	{
		SetReplicatedToConnection(UpdateInfo.NetRefHandle, UpdateInfo.ConnectionId, UpdateInfo.bShouldReplicate);
	}
	CharacterSubsystem->ClearPendingPawnReplicationUpdateInfos();
}
