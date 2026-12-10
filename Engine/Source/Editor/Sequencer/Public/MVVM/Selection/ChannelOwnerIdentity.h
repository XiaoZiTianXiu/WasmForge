// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

class FCurveModel;
class UObject;

namespace UE::Sequencer
{

class FChannelModel;

/**
 * Identifies a channel by its owning object and name, rather than by its channel or curve model,
 * which is recreated whenever the owning object's channel proxy or curve tree is rebuilt.
 */
struct FChannelOwnerIdentity
{
	/** Identifies a channel model by its section and channel name */
	static SEQUENCER_API FChannelOwnerIdentity FromChannel(const FChannelModel& InChannel);

	/** Identifies a curve by its owning object and channel name, matching what its channel model reports */
	static FChannelOwnerIdentity FromCurve(const FCurveModel& InCurve);

	FChannelOwnerIdentity() = default;
	FChannelOwnerIdentity(UObject* const InOwner, FName InChannelName);

	bool operator==(const FChannelOwnerIdentity& InOther) const;

	/** The object that owns the channel, typically a UMovieSceneSection */
	TWeakObjectPtr<UObject> WeakOwner;

	/** The channel's name on its owner */
	FName ChannelName;
};

/** Hashes an identity by its owner and channel name so it can key a map or set */
uint32 GetTypeHash(const FChannelOwnerIdentity& InIdentity);

} // namespace UE::Sequencer
