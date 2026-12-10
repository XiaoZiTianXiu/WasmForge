// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"

namespace UE::PixelStreaming2Input
{
	template <typename IntegerSequence>
	struct TPayloadParser;

	template <uint32... Indices>
	struct TPayloadParser<TIntegerSequence<uint32, Indices...>>
	{
		template <typename TupleType>
		static void Parse(TupleType&& Tuple, FArchive& Ar)
		{
			([](auto& Arg, FArchive& Ar) { Ar << Arg; }(Forward<TupleType>(Tuple).template Get<Indices>(), Ar), ...);
		}
	};

	template <typename... Types>
	struct TPayload : public TTuple<std::decay_t<Types>...>
	{
		TPayload(FArchive& Ar)
		{
			TPayloadParser<TMakeIntegerSequence<uint32, sizeof...(Types)>>::Parse(*this, Ar);
		}
	};
} // namespace UE::PixelStreaming2Input
