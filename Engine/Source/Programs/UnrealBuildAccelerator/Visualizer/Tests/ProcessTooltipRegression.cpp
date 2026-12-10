// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define UBA_TOOLTIP_SELECTION_TEST_ENTRY FixtureSelectionMain
#include "TooltipSelectionRegression.cpp"
#include "Windows/UbaVisualizerWin.h"
#include "Windows/UbaVisualizerBackendGDI.h"

struct OutputContext : SelectionContext
{
	COLORREF color = 0;
	Vector<std::pair<TString, COLORREF>> text;
	void SetTextColor(COLORREF value) override { color = value; }
	void Text(int x, int y, StringView value, const RECT* clip) override
	{
		text.emplace_back(TString(value.data, value.count), color);
		SelectionContext::Text(x, y, value, clip);
	}
};

struct ProcessTooltipView : Visualizer
{
	using Visualizer::Visualizer;
	u32 settingsChanges = 0;
	void MarkSettingsDirty() override { ++settingsChanges; }
};

struct ProcessTooltipBackend : SelectionBackend
{
	u32 contextCreates = 0;
	PaintContext* CreateContext(int width, int height) override
	{
		++contextCreates;
		return SelectionBackend::CreateContext(width, height);
	}
};

static size_t FindRow(const TooltipReport& report, const tchar* label)
{
	for (size_t i = 0; i < report.rows.size(); ++i) if (report.rows[i].label == label) return i;
	return report.rows.size();
}

static void RenderReport(const TooltipReport& source, const wchar_t* filename, bool dark = true)
{
	TestLogger logger; VisualizerConfig config(TC("")); config.useGDI = true; config.DarkMode = dark;
	VisualizerWin owner(config, logger); VisualizerBackendGDI backend(owner); Visualizer view(config, logger, backend);
	view.m_clientWidth = 1100; view.m_clientHeight = 1400;
	view.UpdateDefaultFont(); view.UpdateProcessFont(); view.InitBrushes();
	view.m_selectionPinned = true; view.m_tooltipAnchor = {10, 10};
	TooltipReport report = source; report.layoutWidth = 0;
	HDC dc = CreateCompatibleDC(nullptr);
	BITMAPINFO info{}; info.bmiHeader = {sizeof(BITMAPINFOHEADER), 1100, -1400, 1, 32, BI_RGB};
	void* pixels = nullptr; HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
	Check(bitmap && pixels, "allocate native tooltip raster");
	auto previous = SelectObject(dc, bitmap); SetBkMode(dc, TRANSPARENT);
	VisualizerBackendGDI::PaintContextGDI context(backend, nullptr, dc, {1100, 1400}, dc);
	context.FillRect({0, 0, 1100, 1400}, view.m_backgroundBrush);
	view.PaintTooltipReport(context, report);
	GdiFlush();
	HANDLE file = CreateFile(filename, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	Check(file != INVALID_HANDLE_VALUE, "create native tooltip image");
	BITMAPFILEHEADER header{}; header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(BITMAPINFOHEADER); header.bfSize = header.bfOffBits + 1100 * 1400 * 4;
	DWORD written;
	WriteFile(file, &header, sizeof(header), &written, nullptr);
	WriteFile(file, &info.bmiHeader, sizeof(BITMAPINFOHEADER), &written, nullptr);
	WriteFile(file, pixels, 1100 * 1400 * 4, &written, nullptr);
	::CloseHandle(file); SelectObject(dc, previous); DeleteObject(bitmap); DeleteDC(dc);
}

static void CheckCursorFeedback()
{
	TestLogger logger; VisualizerConfig config(TC("")); config.useGDI = true;
	VisualizerWin view(config, logger);
	view.m_traceView.sessions.emplace_back();
	view.m_processSelected = true;
	view.m_tooltipInteractionReport = view.m_tooltipTextReport = &view.m_processReport;
	view.m_tooltipBounds = {10, 10, 300, 200};
	view.m_tooltipDetailsRect = {20, 60, 280, 80};
	Check(view.GetClientCursor({25, 65}) == IDC_ARROW, "unpinned hover cards do not advertise interactive controls");
	view.m_selectionPinned = true;
	Check(view.GetClientCursor({25, 65}) == IDC_HAND, "pinned Details stays a hand instead of an I-beam");
	Check(view.GetClientCursor({25, 30}) == IDC_IBEAM, "pinned report text retains its selection cursor");
	view.m_tooltipScrollbarTrack = {290, 10, 298, 190};
	Check(view.GetClientCursor({295, 65}) == IDC_ARROW, "scrollbar does not advertise a text action");
	SourceLocation source; source.path = TC("D:/src/Foo.cpp");
	view.m_tooltipSourceLinks.push_back({{20, 90, 150, 105}, &source});
	Check(view.GetClientCursor({25, 95}) == IDC_HAND, "source links retain the hand cursor");
	view.Unselect(); view.m_selectionPinned = false;
	view.m_sessionSelectedIndex = 0; view.m_sessionCollapseSelected = true;
	Check(view.GetClientCursor({200, 30}) == IDC_HAND, "clickable session headers advertise collapse/expand");
	view.m_sessionCollapseSelected = false; view.m_sessionInfoSelected = true;
	Check(view.GetClientCursor({200, 30}) == IDC_HAND, "session info buttons remain clickable");
	view.Unselect();
	Check(view.GetClientCursor({500, 500}) == IDC_ARROW, "noninteractive areas retain the arrow");
}

int wmain(int argc, wchar_t** argv)
{
	CheckCursorFeedback();
	TestLogger logger; ProcessTooltipBackend backend; VisualizerConfig config(TC(""));
	ProcessTooltipView view(config, logger, backend); OutputContext context;
	context.size = {1100, 2000};
	view.m_clientWidth = 1100; view.m_clientHeight = 2000;
	view.UpdateDefaultFont(); view.UpdateProcessFont(); view.InitBrushes();
	auto& trace = view.m_traceView; trace.version = TraceVersion; trace.frequency = GetFrequency();
	trace.sessions.emplace_back().name = TC("Local");
	auto& processes = trace.sessions.back().processors.emplace_back().processes;
	processes.resize(2);
	for (auto& process : processes)
	{
		process.description = TC("Compile Foo.cpp"); process.application = TC("cl.exe");
		process.id = 7; process.stop = MsToTime(1000); process.exitCode = 1;
		ProcessStats ps; SessionStats ss; StorageStats storage; KernelStats kernel;
		ps.peakMemory = 4096; ps.cpuTime = 100;
		u8 data[8192]; BinaryWriter writer(data, 0, sizeof(data));
		ps.Write(writer); ss.Write(writer); storage.Write(writer); kernel.Write(writer);
		process.stats.resize(writer.GetPosition()); memcpy(process.stats.data(), data, writer.GetPosition());
		process.logLines.push_back({TC("D:/src/Foo.cpp(42): error C1234: broken"), LogEntryType_Info});
		process.logLines.push_back({TC("D:/src/Foo.cpp(43): warning C4996: deprecated"), LogEntryType_Info});
		process.logLines.push_back({TC("recorded failure"), LogEntryType_Error});
		process.logLines.push_back({TC("recorded caution"), LogEntryType_Warning});
		process.logLines.push_back({TC("ordinary output from Error.cpp with -Werror"), LogEntryType_Info});
	}
	view.m_processSelected = true; view.m_processSelectedLocation = {0, 0, 0};
	Check(!config.ProcessTooltipDetailsExpanded, "process statistics default to collapsed");
	view.PaintProcessTooltip(context, MsToTime(1000));
	auto& report = view.m_processReport;
	const tchar* mainRows[] = {TC("Binary"), TC("Host"), TC("Process ID"), TC("Started"), TC("Duration"), TC("State"), TC("Details"), TC("Log")};
	for (u32 i = 0; i < sizeof_array(mainRows); ++i) Check(report.rows[i + 1].label == mainRows[i], "summary then Details then process output");
	Check(FindRow(report, TC("Process resources")) == report.rows.size(), "collapsed statistics are not built or laid out");
	bool error = false, warning = false, recordedError = false, recordedWarning = false, ordinary = false;
	for (auto& draw : context.text)
	{
		if (draw.first.find(TC("error C1234")) != TString::npos) error |= draw.second == view.m_textErrorColor;
		if (draw.first.find(TC("warning C4996")) != TString::npos) warning |= draw.second == view.m_textWarningColor;
		if (draw.first == TC("recorded failure")) recordedError |= draw.second == view.m_textErrorColor;
		if (draw.first == TC("recorded caution")) recordedWarning |= draw.second == view.m_textWarningColor;
		if (draw.first.find(TC("ordinary output")) != TString::npos) ordinary |= draw.second == view.m_textColor;
	}
	Check(error && warning && recordedError && recordedWarning && ordinary, "rendered output uses diagnostic and recorded severity, not filenames or -Werror");
	Check(view.m_tooltipSourceLinks.size() >= 2, "colored diagnostic paths remain clickable");
	if (argc > 2) RenderReport(report, argv[2]);
	auto rect = view.m_tooltipDetailsRect; POINT point{rect.left + 5, rect.top + 3};
	Check(!view.HandleTooltipDetailsClick(point), "unpinned hover disclosure is pointer-transparent");
	u32 contextCreates = backend.contextCreates;
	view.UpdateSelection(point);
	Check(backend.contextCreates == contextCreates + 1, "moving over an unpinned hover card hit-tests the process timeline underneath");
	view.m_processSelected = true; view.m_processSelectedLocation = {0, 0, 0}; view.m_selectionPinned = true;
	view.PaintProcessTooltip(context, MsToTime(1000));
	rect = view.m_tooltipDetailsRect; point = {rect.left + 5, rect.top + 3};
	Check(view.HandleTooltipDetailsClick(point), "pinned disclosure remains interactive");
	Check(view.m_config.ProcessTooltipDetailsExpanded && view.m_selectionPinned && view.settingsChanges == 1, "pinned disclosure saves the shared preference");
	view.PaintProcessTooltip(context, MsToTime(1000));
	Check(FindRow(report, TC("Details")) < FindRow(report, TC("Process resources")) && FindRow(report, TC("Process resources")) < FindRow(report, TC("Log")), "expanded statistics sit between summary and output");
	if (argc > 3) RenderReport(report, argv[3]);
	view.m_processSelectedLocation = {0, 0, 1}; view.PaintProcessTooltip(context, MsToTime(1000));
	Check(FindRow(report, TC("Process resources")) != report.rows.size(), "another process inherits expanded details");
	rect = view.m_tooltipDetailsRect;
	Check(view.HandleTooltipDetailsClick({rect.left + 5, rect.top + 3}), "details collapse again");
	view.m_processSelectedLocation = {0, 0, 0}; view.PaintProcessTooltip(context, MsToTime(1000));
	Check(!view.m_config.ProcessTooltipDetailsExpanded && FindRow(report, TC("Process resources")) == report.rows.size(), "collapse is shared across processes");
	Check(report.copyText.find(TC("recorded failure")) != TString::npos, "collapsed copy text still contains process output");
	trace.failedProcesses.push_back({0, 0, 0}); trace.progressErrorCount = 1;
	TooltipReport errors; view.BuildErrorTooltip(errors);
	for (bool dark : {true, false})
	{
		view.m_config.DarkMode = dark; view.InitBrushes();
		context.text.clear(); view.PaintTooltipReport(context, errors);
		bool readableError = false, readableWarning = false, readableSource = false;
		for (auto& draw : context.text)
		{
			if (draw.first.find(TC("error C1234")) != TString::npos || draw.first == TC("recorded failure"))
			{
				Check(draw.second == view.m_textColor, "error blocks use high-contrast text instead of red-on-red");
				readableError = true;
			}
			if (draw.first.find(TC("warning C4996")) != TString::npos)
			{
				Check(draw.second == view.m_textColor, "red error blocks do not inherit process-log severity colors");
				readableWarning = true;
			}
			if (draw.first == TC("D:/src/Foo.cpp:42"))
			{
				Check(draw.second == view.m_textColor, "source locations on red blocks use high-contrast text");
				readableSource = true;
			}
		}
		Check(readableError && readableWarning && readableSource && !view.m_tooltipSourceLinks.empty(), "readable error text and clickable locations in both themes");
		if (dark && argc > 4) RenderReport(errors, argv[4], true);
		if (!dark && argc > 5) RenderReport(errors, argv[5], false);
		context.text.clear(); view.PaintProcessTooltip(context, MsToTime(1000));
		bool processError = false, processWarning = false;
		for (auto& draw : context.text)
		{
			processError |= draw.first == TC("recorded failure") && draw.second == view.m_textErrorColor;
			processWarning |= draw.first == TC("recorded caution") && draw.second == view.m_textWarningColor;
		}
		Check(processError && processWarning, "process output keeps red/yellow severity colors in both themes");
	}
	wchar_t directory[MAX_PATH], filename[MAX_PATH];
	Check(GetTempPath(MAX_PATH, directory) && GetTempFileName(directory, L"uba", 0, filename), "create temporary preference file");
	VisualizerConfig saved(filename); saved.ProcessTooltipDetailsExpanded = true;
	Check(saved.Save(logger), "save details preference");
	VisualizerConfig loaded(filename);
	Check(loaded.Load(logger) && loaded.ProcessTooltipDetailsExpanded, "details preference survives restart");
	DeleteFile(filename);
	puts("Process tooltip regression passed: disclosure/cursors, shared state, process severity colors, error-block contrast, links and copy");
	return 0;
}
