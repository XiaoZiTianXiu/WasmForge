// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/Serialization/InternalNetSerializerDelegates.h"

namespace UE::Net::Private
{

void FInternalNetSerializerDelegates::BroadcastPreFreezeNetSerializerRegistry()
{
	FSimpleMulticastDelegate& PreFreezeNetSerializerRegistryDelegate = GetPreFreezeNetSerializerRegistryDelegate();
	PreFreezeNetSerializerRegistryDelegate.Broadcast();
	PreFreezeNetSerializerRegistryDelegate.Clear();
}

void FInternalNetSerializerDelegates::BroadcastPostFreezeNetSerializerRegistry()
{
	FSimpleMulticastDelegate& PostFreezeNetSerializerRegistryDelegate = GetPostFreezeNetSerializerRegistryDelegate();
	PostFreezeNetSerializerRegistryDelegate.Broadcast();
	PostFreezeNetSerializerRegistryDelegate.Clear();
}

void FInternalNetSerializerDelegates::BroadcastLoadedModulesUpdated()
{
	FSimpleMulticastDelegate& LoadedModulesUpdatedDelegate = GetLoadedModulesUpdatedDelegate();
	LoadedModulesUpdatedDelegate.Broadcast();
}

FSimpleMulticastDelegate& FInternalNetSerializerDelegates::GetPreFreezeNetSerializerRegistryDelegate()
{
	static FSimpleMulticastDelegate PreFreezeNetSerializerRegistryDelegate;
	return PreFreezeNetSerializerRegistryDelegate;
}

FSimpleMulticastDelegate& FInternalNetSerializerDelegates::GetPostFreezeNetSerializerRegistryDelegate()
{
	static FSimpleMulticastDelegate PostFreezeNetSerializerRegistryDelegate;
	return PostFreezeNetSerializerRegistryDelegate;
}

FSimpleMulticastDelegate& FInternalNetSerializerDelegates::GetLoadedModulesUpdatedDelegate()
{
	static FSimpleMulticastDelegate LoadedModulesUpdatedDelegate;
	return LoadedModulesUpdatedDelegate;
}

}
