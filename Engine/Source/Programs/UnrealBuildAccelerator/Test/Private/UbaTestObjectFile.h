// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaVector.h"
#include <string.h>

namespace uba
{
	#pragma pack(push, 1)
	struct TestCoffHeader
	{
		u16 machine = 0x8664;
		u16 sectionCount = 0;
		u32 timeStamp = 0;
		u32 symbolTableOffset = 0;
		u32 symbolCount = 0;
		u16 optionalHeaderSize = 0;
		u16 flags = 0;
	};

	struct TestCoffSection
	{
		u8 name[8] = {};
		u32 virtualSize = 0;
		u32 virtualOffset = 0;
		u32 rawSize = 0;
		u32 rawOffset = 0;
		u32 relocationsOffset = 0;
		u32 lineNumbersOffset = 0;
		u16 relocationCount = 0;
		u16 lineNumberCount = 0;
		u32 flags = 0;
	};

	struct TestCoffRelocation
	{
		u32 applyOffset;
		u32 symbolIndex;
		u16 type;
	};
	#pragma pack(pop)

	static_assert(sizeof(TestCoffHeader) == 20);
	static_assert(sizeof(TestCoffSection) == 40);
	static_assert(sizeof(TestCoffRelocation) == 10);

	template <typename Type>
	Type ReadTest(const u8* data)
	{
		Type value;
		memcpy(&value, data, sizeof(value));
		return value;
	}

	template <typename Type>
	void WriteTest(Vector<u8>& data, u64 offset, const Type& value)
	{
		memcpy(data.data() + offset, &value, sizeof(value));
	}

	Vector<u8> MakeDirectiveObj(const char* directives);
}
