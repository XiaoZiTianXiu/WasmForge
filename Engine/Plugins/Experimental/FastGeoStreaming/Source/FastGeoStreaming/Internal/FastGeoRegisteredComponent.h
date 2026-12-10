// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "FastGeoComponent.h"
#include "FastGeoContainer.h"
#include "FastGeoWeakElement.h"

struct FFastGeoRegisteredComponent
{
	FFastGeoRegisteredComponent(FFastGeoComponent* InComponent)
		: Component(InComponent)
	{
		check(InComponent);
		check(InComponent->GetOwnerContainer());
		RegistrationEpoch = InComponent->GetOwnerContainer()->RegistrationEpoch;
	}

	// Game-thread only -- IsRegistered / IsRegistering below assert IsInGameThread.
	template <class T>
	FORCEINLINE T* TryGetRegistered() const
	{
		if (T* ComponentPtr = Component.Get<T>())
		{
			UFastGeoContainer* Container = ComponentPtr->GetOwnerContainer();
			if (Container &&
				Container->GetWorld() &&
				(Container->IsRegistered() || Container->IsRegistering()) &&
				(Container->RegistrationEpoch == RegistrationEpoch))
			{
				return ComponentPtr;
			}
		}
		return nullptr;
	}

	FORCEINLINE bool operator==(const FFastGeoRegisteredComponent& Other) const
	{
		return Component == Other.Component && RegistrationEpoch == Other.RegistrationEpoch;
	}

private:
	FWeakFastGeoComponent Component;
	int32 RegistrationEpoch = -1;

	friend class UFastGeoWorldSubsystem;
};