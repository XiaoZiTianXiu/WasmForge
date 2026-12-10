// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VVMShape.h"

namespace Verse
{

struct FCreateFieldCacheCase
{
	enum class EKind : uint8
	{
		ValueObjectConstant,
		ValueObjectField,
		NativeStruct,
		UObject,
		Invalid
	};

	EKind Kind = EKind::Invalid;
	uint32 FieldIndex = 0;
	uint32 NextEmergentTypeOffset = 0;

	explicit operator bool() { return Kind != EKind::Invalid; }
};

} // namespace Verse
#endif // WITH_VERSE_VM
