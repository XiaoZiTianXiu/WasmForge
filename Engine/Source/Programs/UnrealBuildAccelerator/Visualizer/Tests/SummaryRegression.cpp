// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain

int wmain(int argc, wchar_t** argv)
{
	Check(argc > 1, "trace argument");
	TestLogger logger; TraceReader reader(logger); TraceView view;
	bool read = reader.ReadFile(view, argv[1], false);
	Check(read || view.endMarkerSeen, "load summary trace (Summary is a terminal reader event)");
	size_t metrics = 0, text = 0, sections = 0, gaps = 0, summaries = 0;
	for (auto& session : view.sessions)
	{
		if (session.summary.empty()) continue;
		++summaries;
		Check(session.summary.size() == session.summaryData.rows.size(), "all source lines represented");
		for (auto& row : session.summaryData.rows)
		{
			if (row.kind == SessionSummary::Kind::Metric)
			{
				++metrics;
				for (auto& value : row.values) Check(FormatSummaryValue(value) == value.legacyText, "legacy units and precision are preserved");
			}
			else if (row.kind == SessionSummary::Kind::Section) ++sections;
			else if (row.kind == SessionSummary::Kind::Gap) ++gaps;
			else { if (++text <= 20) wprintf(L"Preserved text: %s\n", row.name.c_str()); }
		}
	}
	Check(summaries > 0 && metrics > 0, "fixture contains parsed summary metrics");
	printf("PASS: %zu session summaries; %zu metrics, %zu sections, %zu gaps, %zu preserved text rows\n", summaries, metrics, sections, gaps, text);
	return 0;
}
