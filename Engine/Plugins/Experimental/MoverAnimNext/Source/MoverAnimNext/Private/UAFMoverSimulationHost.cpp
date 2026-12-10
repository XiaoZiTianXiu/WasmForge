// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverSimulationHost.h"

#include "MoverSimulation.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::UAF::Mover
{
	namespace
	{
		struct FHostRegistry
		{
			FCriticalSection Lock;
			// Native simulation classes outlive the module, so plain pointers are safe keys.
			TMap<const UClass*, FHostFactory> Factories;
			TMap<TWeakObjectPtr<UMoverSimulation>, TSharedPtr<IUAFMoverSimulationHost>> Hosts;
		};

		FHostRegistry& GetRegistry()
		{
			static FHostRegistry Registry;
			return Registry;
		}
	}

	void RegisterHostFactory(const UClass* SimulationClass, FHostFactory Factory)
	{
		FHostRegistry& Registry = GetRegistry();
		FScopeLock ScopeLock(&Registry.Lock);
		Registry.Factories.Add(SimulationClass, MoveTemp(Factory));
		Registry.Hosts.Reset();
	}

	void UnregisterHostFactory(const UClass* SimulationClass)
	{
		FHostRegistry& Registry = GetRegistry();
		FScopeLock ScopeLock(&Registry.Lock);
		Registry.Factories.Remove(SimulationClass);
		Registry.Hosts.Reset();
	}

	TSharedPtr<IUAFMoverSimulationHost> FindOrCreateHost(UMoverSimulation& Simulation)
	{
		FHostRegistry& Registry = GetRegistry();
		FScopeLock ScopeLock(&Registry.Lock);

		for (auto It = Registry.Hosts.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid(/* bEvenIfPendingKill = */ false, /* bThreadsafeTest = */ true))
			{
				It.RemoveCurrent();
			}
		}

		if (const TSharedPtr<IUAFMoverSimulationHost>* Existing = Registry.Hosts.Find(&Simulation))
		{
			return *Existing;
		}

		const FHostFactory* BestFactory = nullptr;
		const UClass* BestClass = nullptr;
		for (const TPair<const UClass*, FHostFactory>& Pair : Registry.Factories)
		{
			const UClass* Candidate = Pair.Key;
			if (Candidate && Simulation.IsA(Candidate) && (!BestClass || Candidate->IsChildOf(BestClass)))
			{
				BestClass = Candidate;
				BestFactory = &Pair.Value;
			}
		}
		if (!BestFactory)
		{
			return nullptr;
		}

		TSharedPtr<IUAFMoverSimulationHost> Host = (*BestFactory)(Simulation);
		if (Host)
		{
			Registry.Hosts.Add(&Simulation, Host);
		}
		return Host;
	}
}
