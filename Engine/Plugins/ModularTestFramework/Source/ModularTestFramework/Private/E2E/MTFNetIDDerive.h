// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Net/NetIDVariant.h"

class UObject;
class UWorld;

namespace UE::MTF::Private
{
	UE::Net::FNetIDVariant MakeNetIDFromUObject(UObject* Object);

	// Creation-time variant: for a replicated actor on a legacy authority driver, mints the NetGUID the first serialize would assign. Pure read everywhere else.
	UE::Net::FNetIDVariant EnsureNetIDFromUObject(UObject* Object);

	UObject* ResolveUObjectFromNetIDInWorld(const UE::Net::FNetIDVariant& NetID, UWorld* TargetWorld);

	// True for any valid object except actors that are mid-destroy; the legacy GUID cache re-finds those by path, so resolve must refuse them.
	bool IsLiveForHandleResolve(const UObject* Object);
}
