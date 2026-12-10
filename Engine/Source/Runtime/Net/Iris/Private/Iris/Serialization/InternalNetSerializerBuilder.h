// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/Serialization/NetSerializer.h"

namespace UE::Net::Private
{

// This implementation only deals with specifics that only internal NetSerializer implementations are allowed to use.
template<typename NetSerializerImpl>
class TInternalNetSerializerBuilder final
{
private:
	enum class ETrueType : unsigned
	{
		Value = 1
	};

	enum class EFalseType : unsigned
	{
		Value = 0
	};

	struct FTraits
	{
	};

	template<typename U, U> struct FSignatureCheck;
	template<typename> struct FTypeCheck;

	enum ETraits : unsigned
	{
	};

public:
	static constexpr ENetSerializerTraits GetTraits() { return ENetSerializerTraits::None; }

	static void Validate()
	{
	}
};

}
