// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

#if PLATFORM_LINUX && UBA_STUB_BUILD
#include "UbaLinuxRawSyscall.h"
#endif

namespace uba
{
	#if PLATFORM_LINUX
	// Captured once by detours; survives caller environment changes and fork.
	class WatchDogSessionTag
	{
	public:
		const char* Get() const { return m_data; }
		bool Assign(const char* tag)
		{
			if (!tag) return true;
			u32 count = 0;
			while (tag[count] && count + 1 < sizeof(m_data))
			{
				m_data[count] = tag[count];
				++count;
			}
			if (tag[count]) return false; // Never propagate a truncated owner identity.
			m_data[count] = 0;
			return true;
		}
	private:
		char m_data[96] = {};
	};

	#if UBA_STUB_BUILD
	inline void WatchSessionParent(u64 ownerPid)
	{
		// Match preload policy: intermediate parents may exit before their helpers.
		// The owner's orphan reaper still covers the whole process tree.
		if (ownerPid > 0 && ownerPid == (u64)RawSyscall0(110 /* SYS_getppid */))
			(void)RawSyscall6(157 /* SYS_prctl */, 1 /* PR_SET_PDEATHSIG */, 1 /* SIGHUP */, 0, 0, 0, 0);
	}
	#else
	void WatchSessionParent(int ownerPid);
	#endif
	#elif PLATFORM_MAC
	void WatchParentExit();
	#endif
}
