// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaHash.h"

namespace uba
{
	struct CompressedFileHeader
	{
		inline static constexpr u8 Magic[] = { 'U', 'B', 'A', 0x01 };

		CompressedFileHeader(const CasKey& key) : casKey(key)
		{
			memcpy(&magic, Magic, sizeof(magic));
		}

		bool IsValid() const { return memcmp(&magic, Magic, sizeof(Magic)) == 0; }

		u8 magic[sizeof(Magic)];
		CasKey casKey;
	};
}
