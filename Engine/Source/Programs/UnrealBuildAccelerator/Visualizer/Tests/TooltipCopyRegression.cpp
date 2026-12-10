// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include <chrono>

int wmain()
{
	TestLogger logger; HeadlessBackend backend; VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	TooltipReport report;
	report.Add(TooltipReport::Title, TCV("Errors"));
	report.Add(TooltipReport::Text, TCV("error: ")); report.rows.back().copyBlankLineBefore = true;
	report.Add(TooltipReport::SourceLink, TCV("file.cpp:42")); report.rows.back().copyContinuation = true;
	report.Add(TooltipReport::Pair, TCV("Empty")); report.rows.back().indent = 2;
	report.Add(TooltipReport::Stat, TCV("Bytes"), {}, {}, TCV("6kb"));
	report.Add(TooltipReport::Stat, TCV("Time"), {}, TCV("1ms"));
	report.Add(TooltipReport::Stat, TCV("Count"), TCV("7"));
	report.Add(TooltipReport::Stat, TCV("Label"));
	report.layoutRows.resize(report.rows.size());
	v.UpdateTooltipCopyText(report, false);
	Check(report.copyText == TC("Errors\r\n\r\nerror: file.cpp:42\r\n    Empty\t\r\nBytes\t\t\t6kb\r\nTime\t\t1ms\r\nCount\t7\r\nLabel"), "copy preserves diagnostic continuations, blank lines, indentation and empty columns");
	Check(report.copyText.substr(report.layoutRows[2].copyOffset, 11) == TC("file.cpp:42"), "continued source link retains its copy offset");
	Check(report.copyText.substr(report.layoutRows[4].copyValueOffsets[2], 3) == TC("6kb"), "empty columns retain the final value offset");

	for (u32 count : {4000u, 8000u})
	{
		TooltipReport errors;
		TString line; line.resize(200);
		for (u32 i = 0; i < 200; ++i) line[i] = tchar('a' + i % 26);
		for (u32 i = 0; i < count; ++i) errors.Add(TooltipReport::Text, line);
		errors.layoutRows.resize(errors.rows.size());
		auto start = std::chrono::steady_clock::now();
		v.UpdateTooltipCopyText(errors, false);
		auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		printf("Tooltip copy: %u rows, %zu characters, %.3f ms\n", count, errors.copyText.size(), elapsed);
		Check(errors.copyText.size() == size_t(count) * 202 - 2, "large report contains all lines and separators");
		for (u32 i = 0; i < count; ++i)
			Check(errors.layoutRows[i].copyOffset == i * 202 && errors.copyText.substr(i * 202, 200) == line, "every large-report line maps to its original text");
	}
	puts("Tooltip copy regression passed");
	return 0;
}
