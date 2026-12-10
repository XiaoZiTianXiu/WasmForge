// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AVResource.h"

FAVResource::FAVResource(TSharedRef<FAVDevice> const& Device, FAVLayout const& Layout)
	: Device(Device)
	, Layout(Layout)
{
}

FAVResult FAVResource::Validate() const
{
	return EAVResult::Success;
}

void FAVResource::Lock()
{
	Mutex.Lock();
}

FScopeLock FAVResource::LockScope()
{
	return FScopeLock(&Mutex);
}

void FAVResource::Unlock()
{
	Mutex.Unlock();
}
