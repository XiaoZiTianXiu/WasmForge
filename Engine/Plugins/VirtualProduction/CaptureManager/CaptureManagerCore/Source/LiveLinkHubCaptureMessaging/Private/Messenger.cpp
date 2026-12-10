// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Messenger.h"

void FFeatureBase::SetEndpoint(TSharedPtr<FMessageEndpoint> InEndpoint)
{
	FScopeLock ScopeLock(&CriticalSection);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Endpoint = InEndpoint;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

void FFeatureBase::SetAddress(const FMessageAddress& InAddress)
{
	FScopeLock ScopeLock(&CriticalSection);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Address = InAddress;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

FMessageAddress FFeatureBase::GetAddress() const
{
	FScopeLock ScopeLock(&CriticalSection);
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	return Address;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}
