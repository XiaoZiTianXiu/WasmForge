// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

namespace UE::Net::Private
{

class FInternalNetSerializerDelegates
{
public:
	static void BroadcastPreFreezeNetSerializerRegistry();
	static void BroadcastPostFreezeNetSerializerRegistry();
	static void BroadcastLoadedModulesUpdated();

	static FSimpleMulticastDelegate& GetPreFreezeNetSerializerRegistryDelegate();
	static FSimpleMulticastDelegate& GetPostFreezeNetSerializerRegistryDelegate();
	static FSimpleMulticastDelegate& GetLoadedModulesUpdatedDelegate();
};

}
