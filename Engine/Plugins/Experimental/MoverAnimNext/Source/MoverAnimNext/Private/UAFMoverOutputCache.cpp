// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverOutputCache.h"

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Module/AnimNextModuleInstance.h"
#include "MoverComponent.h"
#include "UObject/StrongObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFMoverOutputCache)

namespace UE::UAF::Mover
{
	void FOutputCache::Invalidate()
	{
		Entries.Empty();
		bFilled = false;
		bHasFrame = false;
	}

	const FMoverDataStructBase* FOutputCache::Get(const UScriptStruct* DataType, FOutputFrameSource Source)
	{
		const bool bNewType = DataType && !SubscribedTypes.Contains(DataType);
		if (bNewType)
		{
			SubscribedTypes.Add(DataType);
		}

		if (!bFilled)
		{
			// One read for everything the graph has asked for so far, so every entry comes from the same frame
			bFilled = true;
			bHasFrame = Source([this](const FMoverTimeStep& TimeStep, const FMoverDataCollection& Frame)
				{
					FrameTimeStep = TimeStep;
					for (const TObjectKey<UScriptStruct>& Type : SubscribedTypes)
					{
						if (const FMoverDataStructBase* Entry = Frame.FindDataByType(Type.ResolveObjectPtr()))
						{
							Entries.AddDataByCopy(Entry);
						}
					}
				});
		}
		else if (bNewType && bHasFrame && Entries.FindDataByType(DataType) == nullptr)
		{
			// First asked for after this execution's fill: read it on its own this once, possibly from a newer frame
			// than the rest; the next fill reads it together with the others. Skipped when an entry already copied
			// satisfies the type (a derived type matches a base type lookup): adding would overwrite that entry in
			// place and move it to another frame under a pointer already handed out.
			Source([this, DataType](const FMoverTimeStep&, const FMoverDataCollection& Frame)
				{
					if (const FMoverDataStructBase* Entry = Frame.FindDataByType(DataType))
					{
						Entries.AddDataByCopy(Entry);
					}
				});
		}

		return (bHasFrame && DataType) ? Entries.FindDataByType(DataType) : nullptr;
	}
}

// ---------------------------------------------------------------------------
// FUAFMoverOutputCacheComponent
// ---------------------------------------------------------------------------

void FUAFMoverOutputCacheComponent::OnBeginExecution(float InDeltaTime)
{
	Cache.Invalidate();
}

const UMoverComponent* FUAFMoverOutputCacheComponent::ResolveMoverComponent()
{
	// The actor's component list is a game-thread object. The first lookup runs wherever the first read happens, as a
	// single exposure; after that a mover component that appears later is only looked for again from the game thread,
	// so a module whose actor has no mover does not scan the list from a worker every execution.
	const bool bFirstLookup = !bLookedUpMoverComponent;
	bLookedUpMoverComponent = true;
	if (!MoverComponent.IsValid() && (bFirstLookup || IsInGameThread()))
	{
		if (const UActorComponent* HostComponent = Cast<UActorComponent>(GetModuleInstance().GetObject()))
		{
			if (const AActor* Owner = HostComponent->GetOwner())
			{
				MoverComponent = Owner->FindComponentByClass<UMoverComponent>();
			}
		}
	}
	return MoverComponent.Get();
}

const FMoverDataStructBase* FUAFMoverOutputCacheComponent::Get(const UScriptStruct* DataType)
{
	// Pinned for the read: this runs on whatever thread updates the graph, with no ordering against the component's
	// end of play. The read itself copies under the backend's lock, see UMoverComponent::ReadAdditionalSimulationOutputFrame.
	ResolveMoverComponent();
	const TStrongObjectPtr<const UMoverComponent> Mover = MoverComponent.Pin();
	if (!Mover)
	{
		return nullptr;
	}
	return Cache.Get(DataType, [&Mover](TFunctionRef<void(const FMoverTimeStep&, const FMoverDataCollection&)> Reader)
		{
			return Mover->ReadAdditionalSimulationOutputFrame(Reader);
		});
}

const FMoverTimeStep* FUAFMoverOutputCacheComponent::GetFrameTimeStep()
{
	if (!Cache.HasFrame())
	{
		// A fill with no type asked for still records the frame's time step
		ResolveMoverComponent();
		const TStrongObjectPtr<const UMoverComponent> Mover = MoverComponent.Pin();
		if (!Mover)
		{
			return nullptr;
		}
		Cache.Get(nullptr, [&Mover](TFunctionRef<void(const FMoverTimeStep&, const FMoverDataCollection&)> Reader)
			{
				return Mover->ReadAdditionalSimulationOutputFrame(Reader);
			});
	}
	return Cache.HasFrame() ? &Cache.GetFrameTimeStep() : nullptr;
}
