// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/Serialization/NetSerializers.h"

namespace UE::Net
{

struct FNopNetSerializer
{
	static const uint32 Version = 0;

	typedef void SourceType;
	typedef FNopNetSerializerConfig ConfigType;

	static void Serialize(FNetSerializationContext&, const FNetSerializeArgs&) {}
	static void Deserialize(FNetSerializationContext&, const FNetDeserializeArgs&) {}

	static void SerializeDelta(FNetSerializationContext&, const FNetSerializeDeltaArgs&) {}
	static void DeserializeDelta(FNetSerializationContext&, const FNetDeserializeDeltaArgs&) {}

	static void Quantize(FNetSerializationContext&, const FNetQuantizeArgs&) {}
	static void Dequantize(FNetSerializationContext&, const FNetDequantizeArgs&) {}

	static bool IsEqual(FNetSerializationContext&, const FNetIsEqualArgs&) { return true; }
	static bool Validate(FNetSerializationContext&, const FNetValidateArgs&) { return true; }

	static FNopNetSerializerConfig DefaultConfig;
};

FNopNetSerializerConfig FNopNetSerializer::DefaultConfig;

UE_NET_IMPLEMENT_SERIALIZER(FNopNetSerializer);

}
