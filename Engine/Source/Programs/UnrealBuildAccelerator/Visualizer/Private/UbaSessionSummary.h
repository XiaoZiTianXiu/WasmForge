// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "UbaStringBuffer.h"
#include "UbaVector.h"

namespace uba
{
	// Data model only: no fonts, colors, column widths or trace-version dependencies.
	// A future structured trace event can populate these rows directly and increment
	// revision. The legacy adapter is deliberately separate from the presentation.
	struct SessionSummary
	{
		enum class Unit : u8 { Count, Bytes, Nanoseconds };
		enum class Accuracy : u8 { Exact, Rounded, LessThan };
		struct Value
		{
			TString name; // count, time, bytes, raw, compressed, set, maxCreated, maxAllowed...
			Unit unit = Unit::Count;
			u64 value = 0; // Base units; never reconstruct precise totals from rounded text.
			Accuracy accuracy = Accuracy::Exact;
			TString legacyText; // Preserve the original precision/units; empty for direct data.
		};
		enum class Kind : u8 { Section, Metric, Gap, Text };
		struct Row
		{
			Kind kind = Kind::Text;
			TString name; // Identifiers retain their original spelling and capitalization.
			Vector<Value> values;
			u32 indent = 0;
		};
		Vector<Row> rows;
		u64 revision = 0;
	};

	// Append one existing log line. Unknown/malformed formats survive as Text rows.
	void AppendLegacySummaryLine(SessionSummary& summary, StringView line);
	TString FormatSummaryValue(const SessionSummary::Value& value);
}
