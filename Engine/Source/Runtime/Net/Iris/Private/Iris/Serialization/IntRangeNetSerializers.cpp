// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/Serialization/IntRangeNetSerializers.h"
#include "Iris/Serialization/IntRangeNetSerializerUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IntRangeNetSerializers)

namespace UE::Net
{

struct FInt8RangeNetSerializer : public Private::FIntRangeNetSerializerBase<int8, FInt8RangeNetSerializerConfig>
{
};
UE_NET_IMPLEMENT_SERIALIZER(FInt8RangeNetSerializer);

struct FInt16RangeNetSerializer : public Private::FIntRangeNetSerializerBase<int16, FInt16RangeNetSerializerConfig>
{
};
UE_NET_IMPLEMENT_SERIALIZER(FInt16RangeNetSerializer);

struct FInt32RangeNetSerializer : public Private::FIntRangeNetSerializerBase<int32, FInt32RangeNetSerializerConfig>
{
};
UE_NET_IMPLEMENT_SERIALIZER(FInt32RangeNetSerializer);

struct FInt64RangeNetSerializer : public Private::FIntRangeNetSerializerBase<int64, FInt64RangeNetSerializerConfig>
{
};
UE_NET_IMPLEMENT_SERIALIZER(FInt64RangeNetSerializer);

}
