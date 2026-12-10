// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define UBA_TOOLTIP_SELECTION_TEST_ENTRY TooltipSelectionFixtureMain
#include "TooltipSelectionRegression.cpp"

int wmain()
{
	TestLogger logger; SelectionBackend backend; VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	auto& context = backend.context;
	v.m_clientWidth = 1100; v.m_clientHeight = 1500; context.size = {1100, 1500};
	v.UpdateDefaultFont(); v.UpdateProcessFont(); v.m_selectionPinned = true;
	TooltipReport report;
	report.Add(TooltipReport::Title, TCV("StatsSystem.h.cpp"));
	report.Add(TooltipReport::Pair, TCV("Binary"), TCV("whyinclude.exe"));
	report.Add(TooltipReport::Pair, TCV("Host"), TCV("Local"));
	ProcessStats stats;
	stats.cpuTime = MsToTime(3300); stats.wallTime = MsToTime(3400); stats.startupTime = MsToTime(8); stats.exitTime = MsToTime(65);
	stats.peakMemory = 445600000; stats.peakProcessMemory = 445600000; stats.peakJobMemory = 445600000;
	stats.detoursMemory = 1500000; stats.iopsRead = 36; stats.iopsWrite = 4; stats.iopsOther = 477;
	stats.hostTotalTime = MsToTime(3); stats.createFile.count = 10; stats.createFile.time = MsToTime(1);
	report.AddStats(stats, GetFrequency());
	report.Add(TooltipReport::Section, TCV("Session"));
	report.Add(TooltipReport::Stat, TCV("CreateMmapFromFile"), TCV("2"), TCV("<1ms"));
	report.Add(TooltipReport::Section, TCV("Kernel"));
	report.Add(TooltipReport::Stat, TCV("WriteFile"), TCV("4"), TCV("<1ms"), TCV("5.7kb"));
	report.Add(TooltipReport::Section, TCV("Storage"));
	AtomicU64 bytes(8192); report.AddTimer(TCV("CreateCasBytesRaw"), bytes, GetFrequency());
	report.Add(TooltipReport::Pair, TCV("Transfer sizes"), TCV("8kb raw / 4kb compressed"));
	v.PaintTooltipReport(context, report);
	auto row = [&](const tchar* label) -> size_t {
		for (size_t i = 0; i < report.rows.size(); ++i) if (report.rows[i].label == label) return i;
		Check(false, "expected metric is present"); return 0;
	};
	auto cell = [&](const tchar* label, int column) -> RECT {
		u32 offset = report.layoutRows[row(label)].copyValueOffsets[column];
		for (auto& run : v.m_tooltipTextRuns) if (run.offset == offset) return run.rect;
		Check(false, "metric value is visible and selectable"); return {};
	};
	RECT time = cell(TC("WriteFile"), 1), memory = cell(TC("WriteFile"), 2), count = cell(TC("WriteFile"), 0);
	for (auto label : {TC("CPU time"), TC("Wall time"), TC("Startup time"), TC("Exit time"), TC("CreateMmapFromFile")})
	{
		Check(cell(label, 1).right == time.right, "time values align across resources, lifecycle, session and kernel");
	}
	for (auto label : {TC("Peak memory"), TC("Peak process memory (Windows)"), TC("Peak job memory (Windows)"), TC("Detours memory"), TC("CreateCasBytesRaw")})
		Check(cell(label, 2).right == memory.right, "all memory and byte-only metrics share the bytes column");
	Check(cell(TC("Read operations"), 0).right == count.right && cell(TC("CreateFile"), 0).right == count.right, "resource counts align with detoured operation counts");
	Check(time.left - count.right >= 16 && memory.left - time.right >= 16, "numeric columns have at least 16 pixels of separation");
	Check(count.left - (v.m_tooltipBounds.left + 8 + report.statWidths[0]) >= 18, "label and numeric columns have breathing room");
	Check(report.rows[row(TC("CPU time"))].mutedLabel && report.rows[row(TC("Peak memory"))].mutedLabel, "resource labels retain their quieter color");
	Check(report.layoutRows[row(TC("Transfer sizes"))].valueOffset == report.statWidths[0] + Max(18, v.m_tooltipFont.height + 3), "compound section values start at the common detail rail");
	Check(report.layoutRows[1].valueOffset < report.layoutRows[row(TC("Transfer sizes"))].valueOffset, "identity fields remain compact instead of inheriting the detail label width");
	Check(report.layoutWidth < 480, "populated three-column report stays content-sized below the normal cap");
	v.SelectAllTooltipText(); v.PaintTooltipReport(context, report);
	auto copied = v.GetTooltipCopyText(); int measurements = context.measurements;
	v.PaintTooltipReport(context, report);
	Check(context.measurements == measurements && copied == v.GetTooltipCopyText(), "warm aligned report reuses metrics and preserves selection");
	Check(copied.find(TC("CPU time\t\t")) != TString::npos && copied.find(TC("Peak memory\t\t\t")) != TString::npos, "copied resource values retain semantic time/bytes columns");
	context.size.cx = 280; v.PaintTooltipReport(context, report);
	Check(report.layoutWidth <= 264 && report.layoutRows[row(TC("Peak process memory (Windows)"))].label.size() > 1, "narrow reports wrap labels while keeping aligned numeric columns");
	TooltipReport noBytes; noBytes.Add(TooltipReport::Stat, TCV("CreateFile"), TCV("10"), TCV("2ms"));
	v.PaintTooltipReport(context, noBytes);
	Check(noBytes.statWidths[3] == 0, "unused byte columns do not reserve space");
	puts("PASS: shared resource/lifecycle/operation columns, wider gaps, compact identity, narrow wrapping, missing columns, selection and cached measurements");
	return 0;
}
