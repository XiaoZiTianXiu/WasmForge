// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFNetIDDerive.h"

#include "Engine/NetDriver.h"
#include "Engine/PackageMapClient.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Iris/ReplicationSystem/ObjectReplicationBridge.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"

namespace UE::MTF::Private
{
	UE::Net::FNetIDVariant MakeNetIDFromUObject(UObject* Object)
	{
		if (Object == nullptr)
		{
			return UE::Net::FNetIDVariant();
		}

		UWorld* World = Object->GetWorld();
		UNetDriver* NetDriver = World != nullptr ? World->GetNetDriver() : nullptr;
		if (NetDriver == nullptr)
		{
			return UE::Net::FNetIDVariant();
		}

		if (NetDriver->IsUsingIrisReplication())
		{
			UReplicationSystem* RepSys = NetDriver->GetReplicationSystem();
			UObjectReplicationBridge* Bridge = RepSys != nullptr ? Cast<UObjectReplicationBridge>(RepSys->GetReplicationBridge()) : nullptr;
			if (Bridge == nullptr)
			{
				return UE::Net::FNetIDVariant();
			}

			const UE::Net::FNetRefHandle Handle = Bridge->GetReplicatedRefHandle(Object);
			return Handle.IsValid() ? UE::Net::FNetIDVariant(Handle) : UE::Net::FNetIDVariant();
		}

		if (NetDriver->GetNetGuidCache().IsValid())
		{
			const FNetworkGUID GUID = NetDriver->GetNetGuidCache()->GetNetGUID(Object);
			return GUID.IsValid() ? UE::Net::FNetIDVariant(GUID) : UE::Net::FNetIDVariant();
		}

		return UE::Net::FNetIDVariant();
	}

	UE::Net::FNetIDVariant EnsureNetIDFromUObject(UObject* Object)
	{
		const AActor* Actor = Cast<AActor>(Object);
		if (Actor == nullptr || !Actor->GetIsReplicated())
		{
			return MakeNetIDFromUObject(Object);
		}

		UWorld* World = Actor->GetWorld();
		UNetDriver* NetDriver = World != nullptr ? World->GetNetDriver() : nullptr;
		if (NetDriver == nullptr || NetDriver->IsUsingIrisReplication() || !NetDriver->GetNetGuidCache().IsValid())
		{
			return MakeNetIDFromUObject(Object);
		}

		FNetGUIDCache& GuidCache = *NetDriver->GetNetGuidCache();

		// GetOrAssignNetGUID reassigns read-only entries, so only mint when there is no entry at all.
		if (GuidCache.IsNetGUIDAuthority() && IsLiveForHandleResolve(Object) && !GuidCache.GetNetGUID(Object).IsValid())
		{
			GuidCache.GetOrAssignNetGUID(Object);
		}

		return MakeNetIDFromUObject(Object);
	}

	UObject* ResolveUObjectFromNetIDInWorld(const UE::Net::FNetIDVariant& NetID, UWorld* TargetWorld)
	{
		if (!NetID.IsValid() || TargetWorld == nullptr)
		{
			return nullptr;
		}

		UNetDriver* NetDriver = TargetWorld->GetNetDriver();
		if (NetDriver == nullptr)
		{
			return nullptr;
		}

		UObject* Resolved = nullptr;

		const UE::Net::FNetIDVariant::FVariantType Variant = NetID.GetVariant();
		if (Variant.IsType<UE::Net::FNetRefHandle>())
		{
			UReplicationSystem* RepSys = NetDriver->GetReplicationSystem();
			UObjectReplicationBridge* Bridge = RepSys != nullptr ? Cast<UObjectReplicationBridge>(RepSys->GetReplicationBridge()) : nullptr;
			Resolved = Bridge != nullptr ? Bridge->GetReplicatedObject(Variant.Get<UE::Net::FNetRefHandle>()) : nullptr;
		}
		else if (Variant.IsType<FNetworkGUID>() && NetDriver->GetNetGuidCache().IsValid())
		{
			Resolved = NetDriver->GetNetGuidCache()->GetObjectFromNetGUID(Variant.Get<FNetworkGUID>(), /*bIgnoreMustBeMapped=*/true);
		}

		return IsLiveForHandleResolve(Resolved) ? Resolved : nullptr;
	}

	bool IsLiveForHandleResolve(const UObject* Object)
	{
		if (!::IsValid(Object))
		{
			return false;
		}

		// The legacy GUID cache re-finds destroyed-but-uncollected actors by cached path; treat mid-destroy as gone, matching Iris EndReplication.
		const AActor* Actor = Cast<AActor>(Object);
		return Actor == nullptr || !Actor->IsActorBeingDestroyed();
	}
}
