// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StandardEventSubscribers/SubsonicEventSubscriberBase.h"

namespace UE::Subsonic
{
	void USubsonicEventSubscriberBase::Initialize(FSubsystemCollectionBase& Collection)
	{
		Core::ISubsonicEventSubscriberInterface::Register();
	}

	void USubsonicEventSubscriberBase::Deinitialize()
	{
		Core::ISubsonicEventSubscriberInterface::Unregister();
	}
} // namespace UE::Subsonic