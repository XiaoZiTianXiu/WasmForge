// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"

class AActor;
class FPrimitiveComponentId;
class UAvaBroadcast;

namespace UE::AvaMedia::PlayableUtils
{
	void AddPrimitiveComponentIds(const AActor* InActor, TSet<FPrimitiveComponentId>& InComponentIds);

	/** Returns true if the broadcast's current profile for the given channel is configured to have local play */
	bool HasLocalPlay(const UAvaBroadcast& InBroadcast, FName InChannelName);

	/** Returns true if the broadcast's current profile for the given channel is configured to have remote play */
	bool HasRemotePlay(const UAvaBroadcast& InBroadcast, FName InChannelName);
}