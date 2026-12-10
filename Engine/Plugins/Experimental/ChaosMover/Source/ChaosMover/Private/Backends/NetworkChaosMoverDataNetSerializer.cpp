// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetworkChaosMoverDataNetSerializer.h"
#include "MoverSimulationTypes.h"

#include "Iris/ReplicationState/PropertyNetSerializerInfoRegistry.h"
#include "Iris/Serialization/NetSerializerDelegates.h"

namespace UE::Net
{

// Why these structs are registered as last-resort.
//
// Iris normally builds a descriptor from a struct's UPROPERTYs and serializes only those. That does not work for the
// Mover payloads we replicate inside FNetworkChaosMoverInputData and FNetworkChaosMoverStateData: FMoverDataCollection
// is a TArray<TSharedPtr<FMoverDataStructBase>>, and FMoverSyncState keeps its layered moves and movement modifiers in
// the same kind of container. None of that is reflected, so a descriptor-based serializer would send empty collections
// and the receiving side would get inputs and states with nothing in them.
//
// A last-resort registration tells Iris to stop descending here and call the struct's own NetSerialize, which knows
// how to walk those collections. The price is that Iris cannot delta-compress inside them: each struct travels as one
// blob, and the whole blob is resent whenever anything in it changes.
UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(MoverInputCmdContext);
UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(MoverSyncState);

// Covers FMoverDataCollection members replicated outside the two structs above.
UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(MoverDataCollection);

void RegisterNetworkChaosMoverIrisSerializers() {}

} // namespace UE::Net
