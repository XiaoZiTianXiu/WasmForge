// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizerSource.h"

namespace uba
{
	bool IsSourceFilePath(StringView path)
	{
		if (!path.count || path.count > 32760) return false;
		// Source/document/build-artifact paths, never shell commands, URI schemes, device
		// names, UNC shares or executable/script associations from untrusted logs.
		if (path.count > 1 && (path.data[0] == '/' || path.data[0] == '\\') && (path.data[1] == '/' || path.data[1] == '\\')) return false;
		for (u32 i = 0; i < path.count; ++i)
		{
			tchar c = path.data[i];
			if (c < 32 || c == '"' || c == '<' || c == '>' || c == '|' || c == '?' || c == '*') return false;
			if (c == ':' && !(i == 1 && ((path.data[0] >= 'A' && path.data[0] <= 'Z') || (path.data[0] >= 'a' && path.data[0] <= 'z')) && path.count > 2 && (path.data[2] == '/' || path.data[2] == '\\'))) return false;
		}
		TString lower(path.data, path.count);
		for (auto& c : lower) c = ToLower(c);
		for (auto extension : {TC(".obj"), TC(".o"), TC(".lib"), TC(".a"), TC(".pdb"), TC(".pch"), TC(".rsp"), TC(".log"), TC(".res"), TC(".bc")})
			if (ToView(lower).EndsWith(ToView(extension))) return true;
		for (auto extension : {TC(".cpp"), TC(".cc"), TC(".c"), TC(".cxx"), TC(".h"), TC(".hpp"), TC(".hxx"), TC(".inl"), TC(".ixx"), TC(".cs"), TC(".mm"), TC(".m"), TC(".ispc"), TC(".usf"), TC(".ush"), TC(".hlsl"), TC(".glsl"), TC(".metal"), TC(".rc"), TC(".txt"), TC(".json"), TC(".xml"), TC(".ini"), TC(".toml"), TC(".yaml"), TC(".yml"), TC(".uplugin"), TC(".uproject"), TC(".props"), TC(".targets")})
			if (ToView(lower).EndsWith(ToView(extension))) return true;
		return false;
	}

	bool FindDiagnosticPath(StringView text, u32 from, u32& begin, u32& length)
	{
		for (u32 i = from; i < text.count; ++i)
		{
			tchar previous = i ? text.data[i - 1] : ' ';
			if (previous != ' ' && previous != '\t' && previous != '=' && previous != '(' && previous != '[' && previous != '"' && previous != '\'') continue;
			tchar c = text.data[i];
			bool drive = ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) && i + 2 < text.count && text.data[i + 1] == ':' && (text.data[i + 2] == '/' || text.data[i + 2] == '\\');
			bool posix = c == '/' && i + 1 < text.count && text.data[i + 1] != '/';
			if (!drive && !posix) continue;
			bool quoted = previous == '"' || previous == '\'';
			u32 end = i;
			while (end < text.count)
			{
				tchar next = text.data[end];
				if (quoted ? next == previous : (next == ' ' || next == '\t' || next == '"' || next == '\'' || next == ';')) break;
				++end;
			}
			if (!quoted) while (end > i && (text.data[end - 1] == ')' || text.data[end - 1] == ']' || text.data[end - 1] == ',' || text.data[end - 1] == '.')) --end;
			if (!IsSourceFilePath(StringView(text.data + i, end - i))) continue;
			begin = i; length = end - i; return true;
		}
		return false;
	}

	bool ParseDiagnosticSource(StringView text, SourceLocation& location, u32& messageOffset, bool* includedFrom)
	{
		location = {}; messageOffset = 0;
		if (includedFrom) *includedFrom = false;
		if (!text.count) return false;
		u32 start = 0;
		while (start < text.count && (text.data[start] == ' ' || text.data[start] == '\t')) ++start;
		// Clang/GCC include stacks prefix the location; never treat that prose as
		// part of a relative path or search arbitrary diagnostic text for filenames.
		bool include = false;
		for (auto prefix : {TCV("In file included from "), TCV("from ")})
			if (StringView(text.data + start, text.count - start).StartsWith(prefix))
			{
				start += prefix.count;
				while (start < text.count && (text.data[start] == ' ' || text.data[start] == '\t')) ++start;
				include = true;
				break;
			}
		bool quoted = start < text.count && text.data[start] == '"';
		if (quoted) ++start;
		auto number = [&](u32& at, u32& value) {
			u32 begin = at; value = 0;
			while (at < text.count && text.data[at] >= '0' && text.data[at] <= '9')
			{
				u32 digit = text.data[at++] - '0';
				if (value > (~0u - digit) / 10) return false;
				value = value * 10 + digit;
			}
			return at > begin && value != 0;
		};
		for (u32 i = start + 1; i < text.count; ++i)
		{
			tchar delimiter = text.data[i];
			if (delimiter != '(' && delimiter != ':') continue;
			u32 at = i + 1, line = 0, column = 0;
			if (!number(at, line)) continue;
			if (delimiter == '(')
			{
				if (at < text.count && text.data[at] == ',') { ++at; if (!number(at, column)) continue; }
				if (at == text.count || text.data[at++] != ')') continue;
				if (at == text.count || text.data[at++] != ':') continue;
			}
			else
			{
				if (at < text.count && text.data[at] == ':')
				{
					++at;
					if (at < text.count && text.data[at] >= '0' && text.data[at] <= '9')
					{
						if (!number(at, column)) continue;
						if (at < text.count && (text.data[at] == ':' || (include && text.data[at] == ','))) ++at;
						else if (!include || at != text.count) continue;
					}
				}
				else if (include && at < text.count && text.data[at] == ',') ++at;
				else if (!include || at != text.count) continue;
			}
			u32 end = i;
			if (quoted) { if (end <= start || text.data[end - 1] != '"') continue; --end; }
			StringView path(text.data + start, end - start);
			if (!IsSourceFilePath(path)) continue;
			location.path.assign(path.data, path.count); location.line = line; location.column = column;
			while (at < text.count && (text.data[at] == ' ' || text.data[at] == '\t')) ++at;
			messageOffset = at;
			if (includedFrom) *includedFrom = include;
			return true;
		}
		return false;
	}
}
