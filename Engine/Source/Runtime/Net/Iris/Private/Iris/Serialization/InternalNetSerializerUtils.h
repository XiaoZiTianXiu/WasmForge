// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/Serialization/InternalNetSerializers.h"
#include "Iris/Serialization/NetSerializers.h"

namespace UE::Net
{

bool IsStructNetSerializer(const FNetSerializer* Serializer);
bool IsArrayPropertyNetSerializer(const FNetSerializer* Serializer);
IRISCORE_API bool IsObjectReferenceNetSerializer(const FNetSerializer* Serializer);

}

namespace UE::Net
{

inline bool IsStructNetSerializer(const FNetSerializer* Serializer)
{
	return Serializer == &UE_NET_GET_SERIALIZER(FStructNetSerializer);
}

inline bool IsArrayPropertyNetSerializer(const FNetSerializer* Serializer)
{
	return Serializer == &UE_NET_GET_SERIALIZER(FArrayPropertyNetSerializer);
}

inline bool IsOptionalPropertyNetSerializer(const FNetSerializer* Serializer)
{
	return Serializer == &UE_NET_GET_SERIALIZER(FOptionalPropertyNetSerializer);
}


}
