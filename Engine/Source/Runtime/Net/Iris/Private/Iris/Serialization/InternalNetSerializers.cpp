// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/Serialization/InternalNetSerializers.h"
#include "Iris/ReplicationState/ReplicationStateDescriptor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InternalNetSerializers)

FArrayPropertyNetSerializerConfig::FArrayPropertyNetSerializerConfig()
: FNetSerializerConfig()
{
	ConfigTraits = ENetSerializerConfigTraits::NeedDestruction;
}

FArrayPropertyNetSerializerConfig::~FArrayPropertyNetSerializerConfig() = default;

FOptionalPropertyNetSerializerConfig::FOptionalPropertyNetSerializerConfig()
: FNetSerializerConfig()
{
	// We have a generated descriptor, indicate that it must be destroyed
	ConfigTraits = ENetSerializerConfigTraits::NeedDestruction;
}

FOptionalPropertyNetSerializerConfig::~FOptionalPropertyNetSerializerConfig() = default;

