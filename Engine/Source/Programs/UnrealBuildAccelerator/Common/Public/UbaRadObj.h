// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

namespace uba
{
	class Logger;
	class WorkManager;

	inline constexpr u64 RadObjMagic = 0x3130304A424F4C52ull; // "RLOBJ001"

	bool IsRadObj(const void* data, u64 size);

	// Reconstructs the original object byte stream. On success outData is
	// allocated with malloc and ownership is transferred to the caller.
	bool DecodeRadObj(Logger& logger, const void* data, u64 size, u8*& outData, u64& outSize, const tchar* hint);

	// Builds the production RLOBJ001 layout once, then writes it over the input
	// buffer. The caller may grow/remap the buffer between Prepare and
	// WriteInPlace; no pointers into the input are retained.
	class RadObjWriter
	{
	public:
		explicit RadObjWriter(Logger& logger);
		~RadObjWriter();

		bool Prepare(const void* data, u64 size, const tchar* hint);
		u64 GetRequiredCapacity() const;
		bool WriteInPlace(void* data, u64 capacity, u64& outSize, const tchar* hint, WorkManager* workManager = nullptr);

	private:
		struct Impl;
		Impl* m_impl;

		RadObjWriter(const RadObjWriter&) = delete;
		RadObjWriter& operator=(const RadObjWriter&) = delete;
	};
}
