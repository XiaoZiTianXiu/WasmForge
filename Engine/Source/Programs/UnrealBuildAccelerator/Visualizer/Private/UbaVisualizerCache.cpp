// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaTraceReader.h"

namespace uba
{
	bool TraceView::IsCacheStatusRow(u64 key) const
	{
		if ((key >> 32) != 1) return false;
		auto it = statusMap.find((1ull << 32) | 6);
		if (it == statusMap.end() || it->second.text.find(TC("Hits ")) != 0 || it->second.text.find(TC(" Misses ")) == TString::npos) return false;
		// Preserve custom rows which happen to reuse the scheduler coordinates.
		for (auto heading = statusMap.lower_bound(1ull << 32); heading != it; ++heading)
			if (!heading->second.text.empty() && heading->second.text != TC("Cache")) return false;
		return u32(key) == 1 || u32(key) == 6;
	}

	bool TraceView::GetCacheStatus(StringBufferBase& text) const
	{
		auto it = statusMap.find((1ull << 32) | 6);
		bool counts = IsCacheStatusRow((1ull << 32) | 6);
		bool interacted = cacheActivityObserved || !cacheWrites.empty();
		if (counts)
			for (tchar c : it->second.text) // The scheduler emits numeric Hits/Misses; zeroes alone are not activity.
				if (c >= '1' && c <= '9') { interacted = true; break; }
		if (!interacted) return false;
		text.Append(TCV("Cache  "));
		if (counts) text.Append(it->second.text);
		else if (!cacheWrites.empty()) text.Appendf(TC("%u writes"), u32(cacheWrites.size()));
		else text.Append(TCV("active"));
		return true;
	}
}
