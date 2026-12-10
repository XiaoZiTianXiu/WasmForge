// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaObjectFile.h"

namespace uba
{
	class ObjectFileMachO : public ObjectFile
	{
	public:
		ObjectFileMachO();
		virtual bool Parse(Logger& logger, ObjectFileParseMode parseMode, const tchar* hint) override;

	private:
		u64 m_symtabOffset = 0;
		u32 m_symbolCount = 0;
		u64 m_strtabOffset = 0;
		u32 m_strtabSize = 0;
	};

	bool IsMachOFile(const u8* data, u64 dataSize);
}
