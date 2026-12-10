// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaSessionSummary.h"
#include "UbaLogger.h"

namespace uba
{
	namespace
	{
		bool Space(tchar c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
		bool Digit(tchar c) { return c >= '0' && c <= '9'; }
		TString Trim(StringView text)
		{
			u32 begin = 0, end = text.count;
			while (begin < end && Space(text.data[begin])) ++begin;
			while (end > begin && Space(text.data[end - 1])) --end;
			return TString(text.data + begin, end - begin);
		}
		bool Quantity(const TString& text, SessionSummary::Value& out)
		{
			using Unit = SessionSummary::Unit;
			using Accuracy = SessionSummary::Accuracy;
			size_t i = 0; bool less = !text.empty() && text[0] == '<';
			if (less) ++i;
			if (i == text.size() || !Digit(text[i])) return false;
			u64 whole = 0, fraction = 0, divisor = 1;
			while (i < text.size() && Digit(text[i]))
			{
				u64 digit = text[i++] - '0';
				if (whole > (~u64(0) - digit) / 10) return false;
				whole = whole * 10 + digit;
			}
			if (i < text.size() && text[i] == '.')
			{
				++i;
				if (i == text.size() || !Digit(text[i])) return false;
				while (i < text.size() && Digit(text[i]))
				{
					if (divisor >= 1000000000) return false;
					fraction = fraction * 10 + (text[i++] - '0'); divisor *= 10;
				}
			}
			TString suffix = text.substr(i);
			u64 factor = 1;
			out.unit = Unit::Count;
			if (suffix == TC("b")) out.unit = Unit::Bytes;
			else if (suffix == TC("kb")) { out.unit = Unit::Bytes; factor = 1000; }
			else if (suffix == TC("mb")) { out.unit = Unit::Bytes; factor = 1000000; }
			else if (suffix == TC("gb")) { out.unit = Unit::Bytes; factor = 1000000000; }
			else if (suffix == TC("tb")) { out.unit = Unit::Bytes; factor = 1000000000000ull; }
			else if (suffix == TC("ns")) out.unit = Unit::Nanoseconds;
			else if (suffix == TC("us")) { out.unit = Unit::Nanoseconds; factor = 1000; }
			else if (suffix == TC("ms")) { out.unit = Unit::Nanoseconds; factor = 1000000; }
			else if (suffix == TC("s")) { out.unit = Unit::Nanoseconds; factor = 1000000000; }
			else if (!suffix.empty() || divisor != 1 || less) return false;
			if (whole > ~u64(0) / factor || fraction > ~u64(0) / factor) return false;
			u64 partial = fraction * factor / divisor;
			if (less && fraction * factor % divisor) return false; // Do not truncate a bound to a smaller base-unit value.
			if (whole * factor > ~u64(0) - partial) return false;
			out.value = whole * factor + partial;
			out.accuracy = less ? Accuracy::LessThan : (factor > 1 || divisor > 1 ? Accuracy::Rounded : Accuracy::Exact);
			out.name = out.unit == Unit::Count ? TC("count") : out.unit == Unit::Bytes ? TC("bytes") : TC("time");
			out.legacyText = text;
			return true;
		}
	}

	void AppendLegacySummaryLine(SessionSummary& summary, StringView line)
	{
		using Kind = SessionSummary::Kind;
		using Unit = SessionSummary::Unit;
		++summary.revision;
		auto& row = summary.rows.emplace_back();
		row.name = Trim(line);
		if (row.name.empty()) { row.kind = Kind::Gap; return; }
		u32 leading = 0;
		while (leading < line.count && Space(line.data[leading])) ++leading;
		row.indent = leading > 2 ? 1 : 0; // Existing summaries have a two-space outer margin.
		if (row.name.size() >= 6 && row.name.compare(0, 3, TC("---")) == 0 && row.name.compare(row.name.size() - 3, 3, TC("---")) == 0)
		{
			size_t begin = 0, end = row.name.size();
			while (begin < end && (row.name[begin] == '-' || Space(row.name[begin]))) ++begin;
			while (end > begin && (row.name[end - 1] == '-' || Space(row.name[end - 1]))) --end;
			if (begin == end) return; // Preserve arbitrary separator-only diagnostics.
			row.name = row.name.substr(begin, end - begin);
			const TString suffix = TC(" stats summary");
			if (row.name.size() > suffix.size() && row.name.compare(row.name.size() - suffix.size(), suffix.size(), suffix) == 0)
				row.name.resize(row.name.size() - suffix.size());
			row.kind = Kind::Section; row.indent = 0;
			return;
		}
		// Prefer explicit padding boundaries, preserving spaces/digits inside names.
		size_t split = TString::npos;
		for (size_t i = 1; i < row.name.size(); ++i)
			if (Space(row.name[i]) && (row.name[i] == '\t' || (i + 1 < row.name.size() && Space(row.name[i + 1])))) { split = i; break; }
		if (split == TString::npos) return;
		TString name = Trim(ToView(row.name.substr(0, split)));
		Vector<TString> tokens;
		for (size_t i = split; i < row.name.size();)
		{
			while (i < row.name.size() && Space(row.name[i])) ++i;
			size_t begin = i;
			while (i < row.name.size() && !Space(row.name[i])) ++i;
			if (i > begin) tokens.push_back(row.name.substr(begin, i - begin));
		}
		if (tokens.empty() || tokens.size() > 3) return;
		bool workerPair = name == TC("WorkerCount") && tokens.size() == 1;
		if (workerPair)
		{
			auto slash = tokens[0].find('/');
			if (slash == TString::npos) workerPair = false;
			else { TString right = tokens[0].substr(slash + 1); tokens[0].resize(slash); tokens.push_back(std::move(right)); }
		}
		Vector<SessionSummary::Value> values;
		for (auto& token : tokens)
		{
			SessionSummary::Value value;
			if (!Quantity(token, value)) return;
			values.push_back(std::move(value));
		}
		bool rawPair = name == TC("Bytes Raw/Comp"), sizePair = name == TC("SendSize Set/Max");
		if (rawPair || sizePair || workerPair)
		{
			Unit unit = workerPair ? Unit::Count : Unit::Bytes;
			if (values.size() != 2 || values[0].unit != unit || values[1].unit != unit) return;
			values[0].name = rawPair ? TC("raw") : sizePair ? TC("set") : TC("maxCreated");
			values[1].name = rawPair ? TC("compressed") : sizePair ? TC("max") : TC("maxAllowed");
		}
		else
		{
			u32 units = 0;
			for (auto& value : values)
			{
				u32 bit = 1u << u32(value.unit);
				if (units & bit) return; // Ambiguous fields stay intact as text, not guessed columns.
				units |= bit;
			}
		}
		row.kind = Kind::Metric; row.name = std::move(name); row.values = std::move(values);
	}

	TString FormatSummaryValue(const SessionSummary::Value& value)
	{
		if (!value.legacyText.empty()) return value.legacyText;
		StringBuffer<> text;
		if (value.accuracy == SessionSummary::Accuracy::LessThan)
		{
			// Direct structured bounds must stay exact, including sub-millisecond times.
			text.Append('<');
			u64 divisor = 1; const tchar* suffix = TC("");
			if (value.unit == SessionSummary::Unit::Bytes) suffix = TC("b");
			else if (value.unit == SessionSummary::Unit::Nanoseconds)
			{
				if (value.value % 1000000000 == 0) { divisor = 1000000000; suffix = TC("s"); }
				else if (value.value % 1000000 == 0) { divisor = 1000000; suffix = TC("ms"); }
				else if (value.value % 1000 == 0) { divisor = 1000; suffix = TC("us"); }
				else suffix = TC("ns");
			}
			text.AppendValue(value.value / divisor).Append(suffix);
			return TString(text.data, text.count);
		}
		else if (value.accuracy == SessionSummary::Accuracy::Rounded) text.Append('~');
		if (value.unit == SessionSummary::Unit::Bytes) text.Append(BytesToText(value.value).str);
		else if (value.unit == SessionSummary::Unit::Nanoseconds) text.Append(TimeToText(value.value, false, 1000000000).str);
		else text.AppendValue(value.value);
		return TString(text.data, text.count);
	}
}
