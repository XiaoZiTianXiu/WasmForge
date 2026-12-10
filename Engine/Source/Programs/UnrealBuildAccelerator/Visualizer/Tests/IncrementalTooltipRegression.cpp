// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define UBA_TOOLTIP_SELECTION_TEST_ENTRY FixtureSelectionMain
#include "TooltipSelectionRegression.cpp"
#include <chrono>
#include <dwrite.h>
#include <thread>
#include "Windows/UbaVisualizerWin.h"

struct ErrorPaintWindow
{
	VisualizerWin& view;
	u32 paints = 0;
	static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
	{
		auto* self = reinterpret_cast<ErrorPaintWindow*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
		if (message == WM_NCCREATE)
		{
			self = static_cast<ErrorPaintWindow*>(reinterpret_cast<CREATESTRUCT*>(lParam)->lpCreateParams);
			self->view.m_hwnd = hwnd;
			SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
		}
		if (self && message == WM_PAINT)
		{
			++self->paints;
			return self->view.WinProc(hwnd, message, wParam, lParam);
		}
		return DefWindowProc(hwnd, message, wParam, lParam);
	}
};

static void RunNativePaintContinuation()
{
	for (bool gdi : {true, false})
	{
		TestLogger logger; VisualizerConfig config(TC("")); config.useGDI = gdi; config.AutoSaveSettings = false;
		VisualizerWin view(config, logger); ErrorPaintWindow window{view};
		Check(TStrcmp(view.m_backend.GetName(), gdi ? TC("GDI") : TC("D2D")) == 0, "exercise the requested native backend without fallback");
		WNDCLASS wc{}; wc.hInstance = GetModuleHandle(nullptr); wc.lpfnWndProc = ErrorPaintWindow::Proc;
		wc.lpszClassName = L"UbaIncrementalTooltipRegression";
		Check(RegisterClass(&wc) != 0, "register native paint regression window");
		// Windows does not retain update regions for hidden windows. Use a visible
		// window on an isolated, non-input desktop, never on the user's desktop.
		HWND hwnd = CreateWindow(wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, nullptr, nullptr, wc.hInstance, &window);
		Check(hwnd != nullptr, "create native paint regression window");
		view.m_clientWidth = view.m_clientPixelWidth = 640;
		view.m_clientHeight = view.m_clientPixelHeight = 480;
		view.UpdateDefaultFont(); view.UpdateProcessFont();
		// D2D creates its brushes after its render target exists, in Paint().
		if (gdi) view.InitBrushes();
		view.m_traceView.sessions.emplace_back().name = TC("Local");
		view.m_traceView.version = TraceVersion; view.m_traceView.frequency = GetFrequency();
		view.m_traceView.finished = true; view.m_traceView.progressErrorCount = 1;
		view.m_errorsSelected = true; view.m_errorReportCount = 1; view.m_errorReportFailures = 0;
		Check(view.WinProc(hwnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(hwnd), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE)) == TRUE, "native client cursor messages are handled without default override");
		Check(GetCursor() == LoadCursorW(nullptr, IDC_HAND), "native clickable error/header state shows the hand cursor");
		view.m_selectionPinned = true; view.m_tooltipAnchor = {10, 10};
		auto& report = view.m_errorReport;
		report.diagnosticLayout = report.incrementalLayout = report.interactive = true;
		TString text; text.resize(100000);
		for (size_t i = 0; i < text.size(); ++i) text[i] = tchar('a' + i % 26);
		report.Add(TooltipReport::Text, text);
		InvalidateRect(hwnd, nullptr, FALSE);
		UpdateWindow(hwnd);
		Check(window.paints == 1 && view.m_tooltipLayoutPending, "first native paint yields with unfinished diagnostics");
		Check(GetUpdateRect(hwnd, nullptr, FALSE), "WM_PAINT preserves the requested continuation update region");
		while (GetUpdateRect(hwnd, nullptr, FALSE))
		{
			Check(window.paints < 2000, "native paint continuation terminates");
			UpdateWindow(hwnd); // Only service requested paints; no timer, input, or forced invalidation.
		}
		Check(!report.layoutProgress.pending && report.copyText == text, "finished trace completes diagnostics without another external event");
		u32 completedPaints = window.paints;
		UpdateWindow(hwnd);
		Check(window.paints == completedPaints, "completed diagnostics do not produce idle paints");
		report.layoutWidth = 0;
		InvalidateRect(hwnd, nullptr, FALSE); UpdateWindow(hwnd);
		Check(view.m_tooltipLayoutPending && GetUpdateRect(hwnd, nullptr, FALSE), "relayout schedules another bounded paint");
		view.Unselect(); UpdateWindow(hwnd);
		Check(!view.m_tooltipLayoutPending && !GetUpdateRect(hwnd, nullptr, FALSE), "dismissing preparation stops continuation paints");
		printf("Native %s paint continuation: %u paints, completion/idle/dismissal passed\n", gdi ? "GDI" : "D2D", completedPaints);

		auto& processes = view.m_traceView.sessions[0].processors.emplace_back().processes;
		for (u32 i = 0; i < 1169; ++i)
		{
			auto& process = processes.emplace_back();
			process.id = i + 1; process.description = TC("Compile error"); process.exitCode = 1;
			process.logLines.emplace_back().text = TC("D:/src/Foo.cpp(42): error C1000: failed\r\n  source context");
			view.m_traceView.failedProcesses.push_back({0, 0, i});
		}
		view.m_traceView.progressErrorCount = 1169;
		report = {}; view.m_errorsSelected = true; view.m_selectionPinned = true; view.m_tooltipScroll = 0;
		InvalidateRect(hwnd, nullptr, FALSE);
		for (u32 attempt = 0; report.tops.size() < 5; ++attempt)
		{
			Check(attempt < 8 && GetUpdateRect(hwnd, nullptr, FALSE), "native large list publishes the first error promptly");
			UpdateWindow(hwnd);
		}
		Check(report.buildProgress.pending && report.layoutProgress.pending, "native renderer shows error rows before the full list is prepared");
		while (GetUpdateRect(hwnd, nullptr, FALSE))
		{
			Check(window.paints < 2000, "native 1169-error preparation terminates");
			UpdateWindow(hwnd);
		}
		Check(report.layoutProgress.error == 1169 && report.errorGroups.back().bottom == report.layoutHeight, "native renderer retains all 1169 errors and their scroll extent");
		view.m_tooltipScroll = view.m_tooltipScrollMax;
		InvalidateRect(hwnd, nullptr, FALSE); UpdateWindow(hwnd);
		Check(!view.m_tooltipSourceLinks.empty() && !GetUpdateRect(hwnd, nullptr, FALSE), "native last page renders without restarting preparation");
		printf("Native %s: 1169 errors readable during loading and reachable through the last page\n", gdi ? "GDI" : "D2D");
		DestroyWindow(hwnd); view.m_hwnd = nullptr;
		UnregisterClass(wc.lpszClassName, wc.hInstance);
	}
}

static void CheckNativePaintContinuation()
{
	wchar_t desktopName[96];
	swprintf_s(desktopName, L"UbaTooltipRegression_%lu", ::GetCurrentProcessId());
	HDESK desktop = CreateDesktop(desktopName, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
	Check(desktop != nullptr, "create isolated desktop for native paint regression");
	// D2D may retain internal thread windows. Let this thread exit instead of
	// trying to move it back to the input desktop while those windows exist.
	std::thread paintThread([&]()
	{
		Check(SetThreadDesktop(desktop), "attach paint regression thread to isolated desktop");
		RunNativePaintContinuation();
	});
	paintThread.join();
	// D3D can keep helper threads attached after the paint thread exits. This
	// isolated desktop is process-lifetime; Windows releases it when the test exits.
}

struct IncrementalContext : SelectionContext
{
	u32 largestMeasurement = 0;
	bool preparing = false;
	SIZE GetTextSize(StringView text) override
	{
		largestMeasurement = Max(largestMeasurement, text.count);
		if (text.count)
		{
			Check(!(text.data[0] >= 0xdc00 && text.data[0] <= 0xdfff), "measurement does not start inside a surrogate pair");
			Check(!(text.data[text.count - 1] >= 0xd800 && text.data[text.count - 1] <= 0xdbff), "measurement does not end inside a surrogate pair");
		}
		return SelectionContext::GetTextSize(text);
	}
	void Text(int x, int y, StringView text, const RECT* clip) override
	{
		preparing |= text.Equals(TCV("Preparing diagnostics...")) || text.StartsWith(TCV("Loading more diagnostics..."));
		SelectionContext::Text(x, y, text, clip);
	}
};

// Exercise actual DirectWrite shaping as well as the deterministic operation
// limits above. Deliberately omit a cache to cover cold/evicted layout entries.
struct NativeMeasurementContext : IncrementalContext
{
	IDWriteFactory* factory = nullptr;
	IDWriteTextFormat* format = nullptr;
	NativeMeasurementContext()
	{
		Check(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&factory))), "create DirectWrite factory");
		Check(SUCCEEDED(factory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14, L"en-us", &format)), "create DirectWrite format");
	}
	~NativeMeasurementContext() { format->Release(); factory->Release(); }
	SIZE GetTextSize(StringView text) override
	{
		IncrementalContext::GetTextSize(text);
		IDWriteTextLayout* layout = nullptr;
		Check(SUCCEEDED(factory->CreateGdiCompatibleTextLayout(text.data, text.count, format, 10000, 1000, 1, nullptr, FALSE, &layout)), "create GDI-compatible text layout");
		DWRITE_OVERHANG_METRICS ink{};
		DWRITE_TEXT_METRICS metrics{};
		layout->GetOverhangMetrics(&ink);
		layout->GetMetrics(&metrics);
		layout->Release();
		return {int(metrics.width), int(metrics.height)};
	}
};

int wmain()
{
	CheckNativePaintContinuation();
	TestLogger logger; SelectionBackend backend; VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	IncrementalContext context;
	v.m_clientWidth = context.size.cx; v.m_clientHeight = context.size.cy;
	v.UpdateDefaultFont(); v.UpdateProcessFont(); v.m_selectionPinned = true;
	for (u32 scenario : {0u, 1u, 2u})
	{
		TooltipReport report; report.diagnosticLayout = true; report.interactive = true; report.incrementalLayout = true;
		TString text; text.resize(scenario ? 100000 : 200);
		for (size_t i = 0; i < text.size(); ++i) text[i] = tchar('a' + i % 26);
		// UTF-16 boundaries, explicit line endings, and exact logical copy text.
		text[62] = tchar(0xd83d); text[63] = tchar(0xde42);
		text[130] = '\r'; text[131] = '\n'; text[132] = '\n'; text[133] = '\t';
		for (u32 i = 0; i < (scenario ? 1u : 500u); ++i)
		{
			auto& group = report.errorGroups.emplace_back(); group.firstRow = u32(report.rows.size());
			report.Add(TooltipReport::Section, TCV("Compile error"));
			report.rows.back().copyBlankLineBefore = i != 0;
			for (u32 j = 0; j < (scenario ? 1u : 10u); ++j)
			{
				report.Add(scenario == 2 || j % 2 ? TooltipReport::SourceLink : TooltipReport::Text, text);
				report.rows.back().copyContinuation = j % 3 == 1;
			}
			group.endRow = u32(report.rows.size());
		}
		report.layoutRows.resize(report.rows.size());
		v.UpdateTooltipCopyText(report, false);
		TString expected = report.copyText;
		u32 slices = 0;
		double maxSliceMs = 0;
		for (;;)
		{
			Check(++slices < 20000, "incremental layout makes progress");
			context.largestMeasurement = 0; context.preparing = false;
			int measurements = context.measurements;
			v.m_tooltipLayoutPending = false;
			auto start = std::chrono::steady_clock::now();
			v.PaintTooltipReport(context, report);
			double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			maxSliceMs = Max(maxSliceMs, ms);
			Check(context.largestMeasurement <= 512, "individual measurements are bounded even for a huge link");
			Check(context.measurements - measurements <= 528, "a paint has a bounded measurement budget");
			if (!report.layoutProgress.pending) break;
			Check(v.m_tooltipLayoutPending && context.preparing, "pending work requests another paint and displays feedback");
			Check(!v.m_tooltipTextReport && v.m_tooltipTextRuns.empty(), "partial copy text is never exposed");
			if (slices == 2) context.size.cx -= 100; // Cancel and restart a partial layout on resize.
		}
		Check(slices > 2, "cold layout yields to the window message pump");
		Check(report.copyText == expected, "incremental copy text matches the existing logical report exactly");
		Check(report.tops.size() == report.rows.size(), "every row is laid out once after resize");
		for (size_t i = 0; i < report.rows.size(); ++i)
		{
			auto& row = report.rows[i]; auto& layout = report.layoutRows[i];
			if (row.kind == TooltipReport::SourceLink) Check(layout.linkWidths.size() == layout.label.size(), "all wrapped links have hit-test widths");
			for (size_t part = 0; part < layout.label.size(); ++part)
				Check(ToView(layout.label[part]).Equals(StringView(report.copyText.data() + layout.copyOffset + layout.labelOffsets[part], u32(layout.label[part].size()))), "wrapped copy offsets retain source characters");
		}
		int measurements = context.measurements;
		for (int frame = 0; frame < 40; ++frame)
		{
			v.m_tooltipLayoutPending = false;
			v.m_tooltipScroll = int(u64(v.m_tooltipScrollMax) * frame / 39);
			v.PaintTooltipReport(context, report);
			Check(!v.m_tooltipLayoutPending, "completed cards do not create an idle repaint loop");
			Check(!v.m_tooltipTextRuns.empty(), "completed cards support selection while scrolling");
		}
		Check(context.measurements == measurements, "warm scrolling does not remeasure");
		printf("Scenario %u: %u layout slices, max %.3f ms (headless backend)\n", scenario, slices, maxSliceMs);
		v.ClearTooltipInteraction();
	}
	// The parser resumes at complete physical lines, preserving source links and
	// continuation rows. A live revision must not restart an unfinished snapshot.
	TString log; log.reserve(400000);
	for (u32 i = 0; i < 5000; ++i) log += TC("D:/src/File.cpp(42,7): error: missing symbol\r\n  source context\r\n");
	auto& trace = v.m_traceView;
	trace.sessions.emplace_back().name = TC("Local");
	auto& process = trace.sessions.back().processors.emplace_back().processes.emplace_back();
	process.description = TC("Compile error"); process.exitCode = 1;
	process.logLines.emplace_back().text = log;
	trace.failedProcesses.push_back({0, 0, 0}); trace.progressErrorCount = 1;
	TooltipReport expectedReport; v.BuildErrorTooltip(expectedReport);
	expectedReport.layoutRows.resize(expectedReport.rows.size());
	v.UpdateTooltipCopyText(expectedReport, false);
	v.PaintErrorTooltip(context);
	Check(v.m_errorReport.buildProgress.pending, "large log parsing yields before layout");
	trace.failedProcesses.push_back({0, 0, 0}); trace.progressErrorCount = 2;
	u32 buildSlices = 0;
	while (v.m_errorReport.buildProgress.pending || v.m_errorReport.layoutProgress.pending)
	{
		Check(++buildSlices < 20000, "live snapshot finishes despite new failures");
		Check(v.m_errorReportFailures == 1, "pending snapshot retains its original revision");
		v.PaintErrorTooltip(context);
	}
	Check(v.m_errorReport.copyText == expectedReport.copyText, "batched parsing and layout preserve the synchronous report");
	v.PaintErrorTooltip(context);
	Check(v.m_errorReportFailures == 2, "next revision is accepted after the snapshot finishes");
	while (v.m_errorReport.buildProgress.pending || v.m_errorReport.layoutProgress.pending)
	{
		Check(++buildSlices < 40000, "next live revision finishes");
		v.PaintErrorTooltip(context);
	}
	v.ClearTooltipInteraction();
	printf("Live parsing/layout: %u slices, both revisions completed\n", buildSlices);

	// Large finished builds must expose a readable prefix while the rest loads,
	// rather than keeping all 1169 errors behind a preparation placeholder.
	trace.failedProcesses.clear();
	process.logLines.clear();
	process.logLines.emplace_back().text = TC("D:/src/Large.cpp(17): error C1000: many failures\r\n  source context");
	for (u32 i = 0; i < 1169; ++i) trace.failedProcesses.push_back({0, 0, 0});
	trace.progressErrorCount = 1169; trace.finished = true;
	v.m_errorReport = {}; v.m_tooltipScroll = 0;
	u32 largeSlices = 0;
	do
	{
		Check(++largeSlices < 10, "first diagnostics appear promptly");
		v.PaintErrorTooltip(context);
	}
	while (v.m_errorReport.tops.size() < 5);
	Check(v.m_errorReport.buildProgress.pending && v.m_errorReport.layoutProgress.pending, "first error is readable before all failures are parsed or laid out");
	Check(v.m_errorReport.tops.size() < v.m_errorReport.rows.size(), "only the completed prefix is exposed for painting");
	Check(!v.m_tooltipTextReport, "partial output is not offered as a complete clipboard report");
	while (v.m_errorReport.buildProgress.pending || v.m_errorReport.layoutProgress.pending)
	{
		Check(++largeSlices < 4000, "all 1169 diagnostics eventually finish");
		v.PaintErrorTooltip(context);
	}
	auto& large = v.m_errorReport;
	Check(large.errorGroups.size() == 1169 && large.layoutProgress.error == 1169, "every failed process has a laid-out error block");
	Check(large.errorGroups.back().endRow == large.rows.size() && large.errorGroups.back().bottom == large.layoutHeight, "final error is included in the scrollbar extent");
	for (size_t i = 1; i < large.tops.size(); ++i) Check(large.tops[i] >= large.tops[i - 1], "incremental row positions remain ordered");
	v.m_tooltipScroll = v.m_tooltipScrollMax;
	v.PaintErrorTooltip(context);
	Check(!v.m_tooltipSourceLinks.empty(), "last page of the completed error list remains accessible");
	printf("1169 errors: visible prefix while loading, all errors completed in %u slices\n", largeSlices);
	v.ClearTooltipInteraction();

	NativeMeasurementContext native;
	TooltipReport nativeReport; nativeReport.diagnosticLayout = true; nativeReport.incrementalLayout = true;
	TString nativeText; nativeText.resize(100000);
	for (size_t i = 0; i < nativeText.size(); ++i) nativeText[i] = tchar('a' + i % 26);
	nativeReport.Add(TooltipReport::Section, TCV("Large diagnostic"));
	nativeReport.Add(TooltipReport::SourceLink, nativeText);
	TooltipReport baseline;
	baseline.diagnosticLayout = true;
	baseline.Add(TooltipReport::Section, TCV("Large diagnostic"));
	baseline.Add(TooltipReport::SourceLink, nativeText);
	auto baselineStart = std::chrono::steady_clock::now();
	v.PaintTooltipReport(native, baseline);
	double baselineMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - baselineStart).count();
	Check(native.largestMeasurement == nativeText.size(), "control reproduces the old unbounded measurement");
	v.ClearTooltipInteraction(); native.largestMeasurement = 0;
	u32 nativeSlices = 0;
	double nativeMaxMs = 0;
	do
	{
		Check(++nativeSlices < 20000, "native DirectWrite layout makes progress");
		auto start = std::chrono::steady_clock::now();
		v.PaintTooltipReport(native, nativeReport);
		nativeMaxMs = Max(nativeMaxMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
	while (nativeReport.layoutProgress.pending);
	Check(native.largestMeasurement <= 512, "native DirectWrite never receives the full large diagnostic");
	printf("DirectWrite cold 100k-character link: control %.3f ms in one paint; incremental %u slices, max %.3f ms (timing is observational)\n", baselineMs, nativeSlices, nativeMaxMs);
	v.ClearTooltipInteraction();
	puts("Incremental tooltip regression passed");
	return 0;
}
