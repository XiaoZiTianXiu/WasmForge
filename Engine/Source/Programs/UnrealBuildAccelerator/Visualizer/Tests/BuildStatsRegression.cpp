// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include "UbaVisualizerMenu.h"
#include "Windows/UbaVisualizerWin.h"
#include "Windows/UbaVisualizerBackendGDI.h"

static const TString& Value(const TooltipReport& report, const tchar* label)
{
	for (auto& row : report.rows) if (row.label == label) return row.value;
	Check(false, "expected statistics row exists"); return report.rows[0].value;
}

static size_t Section(const TooltipReport& report, const tchar* title)
{
	for (size_t i = 0; i < report.rows.size(); ++i) if (report.rows[i].kind == TooltipReport::Section && report.rows[i].label == title) return i;
	Check(false, "expected statistics highlight exists"); return 0;
}

static void MakeCopyText(Visualizer& view, TooltipReport& report)
{
	report.layoutRows.resize(report.rows.size());
	view.UpdateTooltipCopyText(report, false);
}

static void RenderReport(const wchar_t* trace, const wchar_t* output)
{
	TestLogger logger; VisualizerConfig config(TC("")); VisualizerWin owner(config, logger);
	VisualizerBackendGDI backend(owner); Visualizer view(config, logger, backend);
	Check(view.m_trace.ReadFile(view.m_traceView, trace, false), "read actual trace for report");
	view.m_fileName.Append(trace);
	view.m_clientWidth = 1100; view.m_clientHeight = 900;
	view.UpdateDefaultFont(); view.UpdateProcessFont(); view.InitBrushes();
	view.BuildStatsReport(view.m_buildStatsReport, 0);
	view.m_selectionPinned = view.m_buildStatsVisible = true; view.m_tooltipAnchor = {160, 30};
	HDC dc = CreateCompatibleDC(nullptr);
	BITMAPINFO info{}; info.bmiHeader = {sizeof(BITMAPINFOHEADER), 1100, -900, 1, 32, BI_RGB};
	void* raw = nullptr; HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
	Check(bitmap && raw, "allocate report raster");
	auto old = SelectObject(dc, bitmap);
	SetBkMode(dc, TRANSPARENT);
	VisualizerBackendGDI::PaintContextGDI context(backend, nullptr, dc, {1100, 900}, dc);
	context.FillRect({0, 0, 1100, 900}, view.m_backgroundBrush);
	view.PaintTooltipReport(context, view.m_buildStatsReport);
	GdiFlush();
	Check(view.m_tooltipScrollMax > 0 && view.m_tooltipBounds.right <= 1100 && view.m_tooltipBounds.bottom <= 900, "long report scrolls within the window");
	HANDLE file = CreateFileW(output, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	Check(file != INVALID_HANDLE_VALUE, "create report screenshot");
	BITMAPFILEHEADER header{}; header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(BITMAPINFOHEADER); header.bfSize = header.bfOffBits + 1100 * 900 * 4;
	DWORD written;
	WriteFile(file, &header, sizeof(header), &written, nullptr); WriteFile(file, &info.bmiHeader, sizeof(BITMAPINFOHEADER), &written, nullptr); WriteFile(file, raw, 1100 * 900 * 4, &written, nullptr); ::CloseHandle(file);
	view.m_tooltipTextReport = &view.m_buildStatsReport;
	Check(view.GetTooltipCopyText(true).find(TC("Time and resource totals")) != TString::npos, "copy includes statistics below the visible viewport");
	wprintf(L"Actual trace report: %s\n", view.m_buildStatsReport.copyText.c_str());
	SelectObject(dc, old); DeleteObject(bitmap); DeleteDC(dc);
}

int wmain(int argc, wchar_t** argv)
{
	TestLogger logger; HeadlessBackend backend; VisualizerConfig config(TC("")); Visualizer view(config, logger, backend);
	auto menu = BuildVisualizerMenu(view, VisualizerMenuKind::Options);
	bool disabled = false; for (auto& row : menu) if (row.command == Popup_BuildStats) disabled = !row.enabled;
	Check(disabled, "statistics menu is disabled without a trace");
	view.m_traceView.sessions.resize(2); view.m_traceView.sessions[0].name = TC("Local host"); view.m_traceView.sessions[1].name = TC("Helper");
	view.m_traceView.version = TraceVersion; view.m_traceView.frequency = GetFrequency() * 2;
	view.m_traceView.finished = false;
	view.m_traceView.progressProcessesTotal = 4; view.m_traceView.progressProcessesDone = 3;
	view.m_traceView.sessions[0].memTotal = 16ull << 30; view.m_traceView.sessions[0].memAvail = {12ull << 30, 8ull << 30};
	const u64 second = MsToTime(1000);
	auto add = [&](u32 host, const tchar* name, u64 start, u64 stop, u32 exit, u64 peak = 0, u64 cpu = 0, u64 jobPeak = 0) -> TraceView::Process& {
		auto& process = view.m_traceView.sessions[host].processors.emplace_back().processes.emplace_back();
		process.id = u32(view.m_traceView.sessions[host].processors.size()) + host * 100;
		process.description = name; process.start = start * second; process.stop = stop == ~u64(0) ? stop : stop * second; process.exitCode = exit; process.isRemote = host != 0;
		if (peak || cpu || jobPeak)
		{
			ProcessStats stats; stats.peakMemory = peak; stats.peakJobMemory = jobPeak; stats.cpuTime = cpu * second * 2;
			u8 data[4096]; BinaryWriter writer(data, 0, sizeof(data)); stats.Write(writer);
			process.stats.resize(writer.GetPosition()); memcpy(process.stats.data(), data, process.stats.size());
		}
		return process;
	};
	add(0, TC("LocalLongest.cpp"), 0, 30, 0, 1ull << 30, 10, 2ull << 30);
	add(1, TC("RemoteCompleted.cpp"), 0, 15, 0, 1ull << 30, 7);
	add(1, TC("RemoteRunning.cpp"), 10, ~u64(0), ~0u).isRacing = true;
	add(0, TC("Cancelled.cpp"), 1, 6, ProcessCancelExitCode);
	add(0, TC("MissingStats.cpp"), 0, 7, 1);
	add(0, TC("Idle"), 0, 900, 0).isIdle = true;
	add(0, TC("Cache"), 0, 1000, 0).type = TraceView::ProcessType_CacheFetchTest;
	add(0, TC("Task"), 0, 1000, 0).type = TraceView::ProcessType_Task;
	view.m_filterString = TC("not-matching-anything"); view.m_config.showFinishedProcesses = false;
	TooltipReport report; view.BuildStatsReport(report, 30 * second);
	Check(report.rows[Section(report, TC("Longest process - overall")) + 2].label == TC("LocalLongest.cpp"), "longest overall ignores idle/cache/task markers and display filters");
	Check(report.rows[Section(report, TC("Longest process - remote")) + 2].label == TC("RemoteRunning.cpp"), "running remote duration participates in highlights");
	Check(report.rows[Section(report, TC("Process using most memory")) + 1].value == BytesToText(2ull << 30).str, "memory uses the recorded Windows job peak");
	Check(Value(report, TC("Process attempts")) == TC("5") && Value(report, TC("Local / remote attempts")) == TC("3 / 2"), "attempt totals distinguish local and remote");
	Check(Value(report, TC("Running local / remote")) == TC("0 / 1") && Value(report, TC("Succeeded / failed")) == TC("2 / 1") && Value(report, TC("Cancelled or returned / unknown")) == TC("1 / 0"), "outcomes and cancellations are separate");
	Check(Value(report, TC("Combined process time")) == TimeToText(77 * second, true).str && Value(report, TC("Average completed attempt")) == TimeToText(57 * second / 4, true).str, "work totals and completed average use correct denominators");
	Check(Value(report, TC("Recorded CPU time")) == TimeToText(17 * second, true).str && Value(report, TC("Memory / CPU samples")) == TC("2 / 2 completed attempts"), "CPU frequency is converted and missing samples remain missing");
	view.m_replay = 1; view.m_paused = true; view.SetReplayPosition(30 * second);
	view.ExecuteContextMenuCommand(Popup_BuildStats);
	Check(view.m_buildStatsVisible && view.m_selectionPinned && view.m_paused, "menu pins the statistics without changing replay state");
	MakeCopyText(view, view.m_buildStatsReport); TString snapshot = view.m_buildStatsReport.copyText;
	view.SetReplayPosition(60 * second);
	Check(view.m_buildStatsReport.copyText == snapshot, "snapshot stays stable for copying while time advances");
	view.m_tooltipTextReport = &view.m_buildStatsReport; view.m_tooltipBounds = {0, 0, 500, 500}; view.OpenContextMenu({30, 30});
	bool refresh = false, copy = false;
	for (auto& row : view.m_contextMenuRows) { refresh |= row.command == Popup_BuildStats; copy |= row.command == Popup_TooltipCopyAll && row.text == TC("Copy all statistics"); }
	Check(refresh && copy, "report context menu exposes refresh and copy all statistics");
	view.ExecuteContextMenuCommand(Popup_BuildStats);
	Check(view.m_buildStatsReport.rows[Section(view.m_buildStatsReport, TC("Longest process - overall")) + 2].label == TC("RemoteRunning.cpp"), "refresh re-evaluates ongoing longest process");
	view.Unselect(); Check(!view.m_buildStatsVisible, "shared dismissal closes statistics");
	view.m_traceView.finished = true; view.BuildStatsReport(report, 99999 * second);
	Check(Value(report, TC("Last recorded process end")) == TimeToText(1000 * second, true).str && Value(report, TC("Running local / remote")) == TC("0 / 0"), "finished traces never use present-day elapsed time for incomplete processes");
	view.m_traceView.Clear(); view.m_traceView.sessions.emplace_back(); view.BuildStatsReport(report, 0);
	Check(Value(report, TC("Recorded CPU time")) == TC("Unavailable") && report.rows[Section(report, TC("Process using most memory")) + 1].label == TC("No recorded data yet."), "empty traces do not fabricate resource measurements");
	puts("PASS: statistics menu, overall/local/remote rankings, live and finished durations, exclusions, outcomes, memory/CPU coverage and units, snapshot/copy/refresh/dismiss");
	if (argc >= 3) RenderReport(argv[1], argv[2]);
	return 0;
}
