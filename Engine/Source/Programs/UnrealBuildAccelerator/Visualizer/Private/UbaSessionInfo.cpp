// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaSessionInfo.h"

namespace uba
{
	void ParseSessionInfo(StringView text, Vector<SessionInfoField>& fields)
	{
		auto trim = [](StringView value) {
			u32 first = 0, end = value.count;
			while (first < end && (value.data[first] == ' ' || value.data[first] == '\t')) ++first;
			while (end > first && (value.data[end - 1] == ' ' || value.data[end - 1] == '\t')) --end;
			return TString(value.data + first, end - first);
		};
		auto add = [&](StringView name, StringView value) { TString v = trim(value); if (!v.empty()) fields.push_back({TString(name.data, name.count), std::move(v)}); };
		struct Key { StringView prefix; StringView name; };
		const Key keys[] = {{TCV("CPU:"), TCV("CPU")}, {TCV("Arch:"), TCV("Architecture")}, {TCV("Mem:"), TCV("Memory")}, {TCV("Cas:"), TCV("Cache")}, {TCV("Zone:"), TCV("Zone")}, {TCV("Host:"), TCV("Host")}, {TCV("AWS:"), TCV("AWS instance")}};
		// The cpu entry names the processor in brackets ("CPU[AMD Ryzen 9 7950X]:", "CPU[Neoverse-N1]:"), so its prefix spans "CPU[", the name, then "]:". Zero means the key does not match
		constexpr u32 CpuBracketPrefix = 4;
		auto matchPrefix = [](StringView text, const Key& key) -> u32
		{
			if (text.StartsWith(key.prefix))
				return key.prefix.count;
			if (!key.prefix.Equals(TCV("CPU:")) || !text.StartsWith(TCV("CPU[")))
				return 0;
			u32 close = CpuBracketPrefix;
			while (close != text.count && text.data[close] != ']')
				++close;
			return close + 1 < text.count && text.data[close + 1] == ':' ? close + 2 : 0;
		};
		for (u32 begin = 0; begin < text.count;)
		{
			u32 end = begin;
			while (end < text.count && text.data[end] != ',') ++end;
			TString part = trim(StringView(text.data + begin, end - begin));
			begin = end + 1;
			if (part.empty()) continue;
			struct Field { u32 position; u32 prefixLen; const Key* key; };
			Vector<Field> found;
			for (u32 i = 0; i < part.size(); ++i)
				if (i == 0 || part[i - 1] == ' ' || part[i - 1] == '\t')
					for (auto& key : keys)
						if (u32 prefixLen = matchPrefix(StringView(part.data() + i, u32(part.size()) - i), key)) { found.push_back({i, prefixLen, &key}); break; }
			if (!found.empty())
			{
				if (found[0].position) add(TCV("Details"), StringView(part.data(), found[0].position));
				for (size_t i = 0; i < found.size(); ++i)
				{
					u32 first = found[i].position + found[i].prefixLen;
					u32 last = i + 1 < found.size() ? found[i + 1].position : u32(part.size());
					TString value = trim(StringView(part.data() + first, last - first));
					if (value.empty()) { add(TCV("Details"), StringView(part.data() + found[i].position, last - found[i].position)); continue; }
					if (found[i].key->prefix.Equals(TCV("AWS:")))
					{
						auto space = value.find(' ');
						if (space != TString::npos) { add(found[i].key->name, ToView(value.substr(0, space))); add(TCV("Capacity"), ToView(value.substr(space + 1))); continue; }
					}
					add(found[i].key->name, value);
					if (found[i].prefixLen > CpuBracketPrefix && found[i].key->prefix.Equals(TCV("CPU:")))
						add(TCV("Processor"), StringView(part.data() + found[i].position + CpuBracketPrefix, found[i].prefixLen - CpuBracketPrefix - 2));
				}
			}
			else if (part == TC("SentryEnabled")) add(TCV("Sentry"), TCV("Enabled"));
			else if (part == TC("NativeSock") || part == TC("MsQuic")) add(TCV("Transport"), part);
			else if (part == TC("Encrypted")) add(TCV("Encryption"), TCV("Enabled"));
			else if (ToView(part).StartsWith(TCV("Linux")) || ToView(part).StartsWith(TCV("Win")) || ToView(part).StartsWith(TCV("Mac"))) add(TCV("Platform"), part);
			else add(TCV("Details"), part);
		}
	}
}
