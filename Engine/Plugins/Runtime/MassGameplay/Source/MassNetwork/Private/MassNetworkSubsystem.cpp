// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassNetworkSubsystem.h"
#include "MassNetEntityProvider.h"
#include "Engine/World.h"
#include "Misc/MTAccessDetector.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassNetworkSubsystem)

uint32 UMassNetworkSubsystem::CurrentNetMassCounter = 0;

namespace UE::Mass::Network::Private
{
	// Single-threaded. Guards CurrentNetMassCounter so any future caller that strays off the GT
	// (e.g. a parallelized observer) trips a check instead of silently producing colliding NetIDs.
	UE_MT_DECLARE_RW_ACCESS_DETECTOR(CurrentNetMassCounterAccessDetector);
}

FMassNetworkID UMassNetworkSubsystem::GetNextAvailableMassNetID()
{
	UE_MT_SCOPED_WRITE_ACCESS(UE::Mass::Network::Private::CurrentNetMassCounterAccessDetector);
	return FMassNetworkID(++CurrentNetMassCounter);
}

bool UMassNetworkSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	// only spin up on real game worlds
	return World && World->IsGameWorld();
}

void UMassNetworkSubsystem::Deinitialize()
{
	OnEntityBound.Clear();
	OnEntityUnbound.Clear();
	RegisteredProviders.Empty();
	Super::Deinitialize();
}

void UMassNetworkSubsystem::RegisterProvider(TScriptInterface<IMassNetEntityProvider> Provider)
{
	if (Provider.GetInterface() == nullptr)
	{
		UE_LOG(LogMassNetwork, Warning, TEXT("RegisterProvider rejected null / non-IMassNetEntityProvider object %s")
			, *GetNameSafe(Provider.GetObject()));
		return;
	}
	if (!RegisteredProviders.Contains(Provider))
	{
		RegisteredProviders.Add(Provider);
		UE_LOG(LogMassNetwork, Log, TEXT("RegisterProvider: %s (now %d providers)")
			, *GetNameSafe(Provider.GetObject()), RegisteredProviders.Num());
	}
}

void UMassNetworkSubsystem::UnregisterProvider(TScriptInterface<IMassNetEntityProvider> Provider)
{
	const int32 Removed = RegisteredProviders.RemoveSingle(Provider);
	if (Removed > 0)
	{
		UE_LOG(LogMassNetwork, Log, TEXT("UnregisterProvider: %s (now %d providers)")
			, *GetNameSafe(Provider.GetObject()), RegisteredProviders.Num());
	}
}

FMassEntityHandle UMassNetworkSubsystem::FindEntityByNetID(FMassNetworkID NetID) const
{
	for (const TScriptInterface<IMassNetEntityProvider>& Provider : RegisteredProviders)
	{
		const IMassNetEntityProvider* AsProvider = Provider.GetInterface();
		if (ensureMsgf(AsProvider, TEXT("RegisteredProviders is not expected to contain null instances")))
		{
			const FMassEntityHandle Found = AsProvider->FindEntityByNetID(NetID);
			if (Found.IsSet())
			{
				return Found;
			}
		}
	}
	return FMassEntityHandle();
}

void UMassNetworkSubsystem::NotifyEntityBound(FMassNetworkID NetID, FMassEntityHandle Entity)
{
	OnEntityBound.Broadcast(NetID, Entity);
}

void UMassNetworkSubsystem::NotifyEntityUnbound(FMassNetworkID NetID, FMassEntityHandle Entity)
{
	OnEntityUnbound.Broadcast(NetID, Entity);
}
