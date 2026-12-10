// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Templates/Tuple.h"
#include "UObject/Class.h"

#include <type_traits>

// USTRUCT path honors WithSerializer/WithStructuredSerializer; non-USTRUCT path uses operator<<.

namespace UE::MTF::Private
{
	namespace Detail
	{
		template <typename T, typename = void>
		struct THasStaticStruct : std::false_type {};

		template <typename T>
		struct THasStaticStruct<T, std::void_t<decltype(T::StaticStruct())>> : std::true_type {};

		template <typename T>
		void DispatchSerialize(FArchive& Ar, T& Value)
		{
			if constexpr (THasStaticStruct<T>::value)
			{
				T::StaticStruct()->SerializeItem(Ar, &Value, nullptr);
			}
			else
			{
				Ar << Value;
			}
		}
	}

	template <typename T>
	void MarshalValue(TArray<uint8>& OutBytes, const T& Value)
	{
		FMemoryWriter Writer(OutBytes, false);
		FObjectAndNameAsStringProxyArchive Proxy(Writer, false);

		Detail::DispatchSerialize(Proxy, const_cast<T&>(Value));
	}

	template <typename T>
	bool MarshalValue(TArray<uint8>& OutBytes, const T& Value, FString& OutError)
	{
		FMemoryWriter Writer(OutBytes, false);
		FObjectAndNameAsStringProxyArchive Proxy(Writer, false);

		Detail::DispatchSerialize(Proxy, const_cast<T&>(Value));

		if (Writer.IsError())
		{
			OutError = TEXT("MarshalValue: archive stream error");
			return false;
		}

		return true;
	}

	template <typename T>
	bool UnmarshalValue(const TArray<uint8>& Bytes, T& OutValue, FString& OutError)
	{
		FMemoryReader Reader(Bytes, false);
		FObjectAndNameAsStringProxyArchive Proxy(Reader, true);

		Detail::DispatchSerialize(Proxy, OutValue);

		if (Reader.IsError())
		{
			OutError = TEXT("UnmarshalValue: archive stream error");
			return false;
		}

		return true;
	}

	template <typename... TArgs>
	void MarshalArgs(TArray<uint8>& OutBytes, const TArgs&... Args)
	{
		FMemoryWriter Writer(OutBytes, false);
		FObjectAndNameAsStringProxyArchive Proxy(Writer, false);

		(Detail::DispatchSerialize(Proxy, const_cast<TArgs&>(Args)), ...);
	}

	template <typename... TArgs>
	bool UnmarshalArgsTuple(const TArray<uint8>& Bytes, TTuple<TArgs...>& Out, FString& OutError)
	{
		FMemoryReader Reader(Bytes, false);
		FObjectAndNameAsStringProxyArchive Proxy(Reader, true);

		Out.ApplyAfter([&Proxy](TArgs&... Unpacked)
		{
			(Detail::DispatchSerialize(Proxy, Unpacked), ...);
		});

		if (Proxy.IsError())
		{
			OutError = TEXT("UnmarshalArgsTuple: archive stream error");
			return false;
		}

		return true;
	}
}
