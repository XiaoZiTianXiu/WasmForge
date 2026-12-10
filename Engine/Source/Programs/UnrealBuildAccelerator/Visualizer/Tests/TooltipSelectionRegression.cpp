// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain

struct SelectionContext : VisualizerBackend::PaintContext
{
	VisualizerBackend::Font font; SIZE size{1100, 1000}; int measurements = 0;
	PenHandle pen = nullptr, borderPen = nullptr;
	bool pinnedLabel = false;
	SIZE GetClientSize() override { return size; }
	void SetPen(PenHandle value) override { pen = value; } void SetBrush(BrushHandle) override {}
	void SetFont(const VisualizerBackend::Font& value, bool = false) override { font = value; }
	void SetTextColor(COLORREF) override {} COLORREF GetTextColor() override { return 0; }
	VisualizerBackend::Font& GetFont() override { return font; }
	void Text(int, int, StringView text, const RECT*) override { if (text.Equals(TCV("Pinned"))) pinnedLabel = true; }
	void FillRect(const RECT&, BrushHandle) override {}
	void Rectangle(int,int,int,int) override { borderPen = pen; } void Line(int,int,int,int) override {}
	void Polyline(u32,const Vector<POINT>&) override {} void PolyPolyline(const POINT*,const u32*,u32) override {}
	SIZE GetTextSize(StringView text) override { ++measurements; return {int(text.count) * 7, font.height}; }
	void DrawCached(TraceView::BitmapCache&, RECT, VisualizerBackend::Font&, RECT, const Function<void(PaintContext&)>&) override {}
	POINT GetCursorClientPos() override { return {0, 0}; }
};
struct SelectionBackend : HeadlessBackend
{
	SelectionContext context;
	PaintContext* CreateContext(int, int) override { return &context; }
	PenHandle CreatePen(COLORREF color) override { return reinterpret_cast<PenHandle>(uintptr_t(color) + 1); }
};

#ifndef UBA_TOOLTIP_SELECTION_TEST_ENTRY
#define UBA_TOOLTIP_SELECTION_TEST_ENTRY wmain
#endif
int UBA_TOOLTIP_SELECTION_TEST_ENTRY()
{
	TestLogger logger; SelectionBackend backend; VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	auto& context = backend.context;
	v.m_clientWidth = 1100; v.m_clientHeight = 1000; v.UpdateDefaultFont(); v.UpdateProcessFont();
	TooltipReport report;
	report.Add(TooltipReport::Title, TCV("Details"));
	report.Add(TooltipReport::Pair, TCV("Helper"), TCV("remote-helper"));
	report.durationRow = 2; report.Add(TooltipReport::Pair, TCV("Duration"), TCV("9.9s"));
	report.Add(TooltipReport::Section, TCV("Detours"));
	report.Add(TooltipReport::Stat, TCV("CreateFile"), TCV("123"), TCV("45ms"), TCV("6kb"));
	report.Add(TooltipReport::Stat, TCV("Host"), {}, TCV("1ms"));
	report.Add(TooltipReport::Spacer, {});
	report.Add(TooltipReport::Stat, TCV("SendFiles"), TCV("7"), TCV("2ms")); report.rows.back().indent = 1;
	report.Add(TooltipReport::Text, TCV("First line\r\n\nSecond line\nThird line"));
	report.Add(TooltipReport::Pair, TCV("Long value"), TCV("A long value that wraps over several lines without losing characters.\r\nSecond value line."));
	for (bool dark : {true, false})
	{
		v.m_config.DarkMode = dark; v.InitBrushes();
		v.m_selectionPinned = false; context.pinnedLabel = false;
		v.PaintTooltipReport(context, report);
		Check(context.borderPen == v.m_separatorPen && !context.pinnedLabel, "hover card has a neutral outline and no pinned label");
		int measured = context.measurements, width = report.layoutWidth, height = report.layoutHeight;
		auto* tops = report.tops.data();
		v.m_selectionPinned = true; v.PaintTooltipReport(context, report);
		Check(v.m_cursorPen != v.m_separatorPen && context.borderPen == v.m_cursorPen && context.pinnedLabel, "pinning immediately accents the outline and labels the footer in both themes");
		Check(measured == context.measurements && width == report.layoutWidth && height == report.layoutHeight && tops == report.tops.data(), "pin feedback reuses layout with no additional text measurement");
		Check(report.copyText.find(TC("Pinned")) == TString::npos, "pinned indicator is not selectable report content");
		context.pinnedLabel = false; v.m_tooltipActionStatus = TC("Could not open here.");
		v.PaintTooltipReport(context, report);
		Check(context.pinnedLabel && context.borderPen == v.m_cursorPen, "action feedback does not hide the pinned state");
		v.m_tooltipActionStatus.clear();
		v.m_selectionPinned = false; context.pinnedLabel = false; v.PaintTooltipReport(context, report);
		Check(context.borderPen == v.m_separatorPen && !context.pinnedLabel, "unpinning restores the hover appearance");
	}
	v.m_selectionPinned = true;
	v.PaintTooltipReport(context, report);
	Check(v.m_tooltipTextReport == &report && !v.m_tooltipTextRuns.empty(), "all structured tooltip layouts support selection, not just errors");
	u32 detailFontSize = v.m_config.tooltipFontSize;
	v.OpenContextMenu({v.m_tooltipBounds.left + 20, v.m_tooltipBounds.top + 20}); v.PaintContextMenu(context);
	Check(v.m_contextMenuZoomRows.size() == 2 && v.m_contextMenuZoomRows[1].text == TC("This menu"), "pinned-detail context menu has detail and menu text zoom rows");
	auto detailPlus = v.m_contextMenuZoomRows[0].plusRect;
	Check(v.m_contextMenuZoomRows[0].text == TC("Detail text size") && v.HandleContextMenuClick({(detailPlus.left + detailPlus.right) / 2, (detailPlus.top + detailPlus.bottom) / 2}) && v.m_config.tooltipFontSize == detailFontSize + 1, "pinned-detail context menu provides its own persistent text zoom");
	v.CloseContextMenu(false); v.PaintTooltipReport(context, report);
	auto point = [&](u32 offset) -> POINT {
		for (auto& run : v.m_tooltipTextRuns)
			if (offset >= run.offset && offset <= run.offset + run.text.count)
				return {run.rect.left + int(offset - run.offset) * 7, run.rect.top + 2};
		Check(false, "selection offset must have a visible text run"); return {};
	};
	auto select = [&](u32 begin, u32 end) {
		POINT first = point(begin), last = point(end);
		Check(v.BeginTooltipSelection(first), "begin selection in pinned details");
		v.UpdateTooltipInteraction(last); v.EndTooltipSelection(last);
	};
	u32 hostValue = report.layoutRows[1].copyValueOffsets[0];
	select(hostValue, hostValue + u32(report.rows[1].value.size()));
	Check(v.GetTooltipCopyText() == TC("remote-helper"), "pair value is selectable independently of its left-hand label");
	u32 time = report.layoutRows[4].copyValueOffsets[1];
	select(time, time + 4);
	Check(v.GetTooltipCopyText() == TC("45ms"), "right-aligned stat values hit-test from their rendered origin");
	select(report.layoutRows[4].copyOffset, report.layoutRows[4].copyValueOffsets[2] + 3);
	Check(v.GetTooltipCopyText() == TC("CreateFile\t123\t45ms\t6kb"), "cross-column selection preserves tab-separated values");
	v.PaintTooltipReport(context, report); int warm = context.measurements;
	v.PaintTooltipReport(context, report);
	Check(warm == context.measurements, "selected multi-column tooltip does not remeasure on warm redraw");
	select(time + 4, time);
	Check(v.GetTooltipCopyText() == TC("45ms"), "reverse numeric selection copies in logical order");
	report.rows[2].value = TC("10m25.2s"); auto* tops = report.tops.data();
	v.PaintTooltipReport(context, report);
	Check(report.tops.data() == tops && v.GetTooltipCopyText() == TC("45ms"), "live duration growth remaps later selections without relayout");
	Check(v.GetTooltipCopyText(true).find(TC("Duration\t10m25.2s")) != TString::npos, "copied duration matches the current display");
	v.SelectAllTooltipText();
	Check(v.GetTooltipCopyText().find(TC("Host\t\t1ms")) != TString::npos, "missing count retains the time column's position");
	Check(v.GetTooltipCopyText().find(TC("\r\n\r\n  SendFiles\t7\t2ms")) != TString::npos, "intentional spacing and nested operation indentation are preserved");
	context.size.cx = 280; v.PaintTooltipReport(context, report);
	Check(report.layoutRows[9].value.size() > 2, "narrow pair values wrap");
	for (auto& run : v.m_tooltipTextRuns)
		Check(ToView(report.copyText.substr(run.offset, run.text.count)).Equals(run.text), "each visible run maps to exact original text, including CRLF and empty lines");
	u32 second = report.layoutRows[8].copyOffset + u32(report.rows[8].label.find(TC("Second line")));
	select(second, second + 6); Check(v.GetTooltipCopyText() == TC("Second"), "selection after explicit newlines has correct character offsets");
	v.SelectAllTooltipText(); auto copied = v.GetTooltipCopyText();
	v.m_tooltipScroll = 100; v.PaintTooltipReport(context, report);
	Check(v.GetTooltipCopyText() == copied, "scroll preserves full selection and offscreen text");
	context.size = {280, 180}; v.m_tooltipScroll = 0; v.PaintTooltipReport(context, report);
	Check(v.m_tooltipScrollMax > 0 && v.m_tooltipScrollPage > 0, "overflowing pinned details expose a scroll range and page size");
	Check(v.m_tooltipScrollbarTrack.right > v.m_tooltipScrollbarTrack.left && v.m_tooltipScrollbarThumb.bottom > v.m_tooltipScrollbarThumb.top, "overflowing pinned details paint a vertical scrollbar");
	for (auto& run : v.m_tooltipTextRuns)
		Check(run.rect.right <= v.m_tooltipScrollbarTrack.left, "scrollbar remains in the card padding and never covers selectable text");
	u32 selectedStart = v.m_tooltipSelectionStart, selectedEnd = v.m_tooltipSelectionEnd;
	POINT thumb{(v.m_tooltipScrollbarThumb.left + v.m_tooltipScrollbarThumb.right) / 2, (v.m_tooltipScrollbarThumb.top + v.m_tooltipScrollbarThumb.bottom) / 2};
	Check(v.BeginTooltipSelection(thumb), "scrollbar thumb captures a pinned-tooltip drag");
	POINT bottom{thumb.x, v.m_tooltipScrollbarTrack.bottom - 1};
	v.UpdateTooltipInteraction(bottom); v.EndTooltipSelection(bottom);
	Check(v.m_tooltipScroll == v.m_tooltipScrollMax, "dragging the scrollbar thumb to the bottom reaches the end of the report");
	Check(v.m_tooltipSelectionStart == selectedStart && v.m_tooltipSelectionEnd == selectedEnd, "scrollbar dragging preserves selected text");
	v.m_tooltipScroll = 0; v.PaintTooltipReport(context, report);
	POINT page{thumb.x, Min(v.m_tooltipScrollbarTrack.bottom - 1, v.m_tooltipScrollbarThumb.bottom + 2)};
	Check(v.BeginTooltipSelection(page), "clicking the scrollbar track is handled by the pinned tooltip");
	v.EndTooltipSelection(page);
	Check(v.m_tooltipScroll == Min(v.m_tooltipScrollPage, v.m_tooltipScrollMax), "scrollbar track click advances by one visible page");
	v.m_selectionPinned = false; v.PaintTooltipReport(context, report);
	Check(v.m_tooltipScrollbarTrack.right == v.m_tooltipScrollbarTrack.left, "hover tooltips do not show a scrollbar");
	v.m_selectionPinned = true;
	context.size = {1100, 1000}; v.m_tooltipScroll = 0;

	// Resource reports must outlive PaintGraphTooltip and retain their cached layout.
	v.m_traceView.sessions.emplace_back(); v.m_traceView.sessions[0].name = TC("Local");
	v.m_stats.sessionIndex = 0; v.m_stats.cpuLoad = .25f; v.m_stats.sampleTime = MsToTime(1000);
	v.m_stats.memTotal = 1024 * 1024; v.m_stats.memAvail = 512 * 1024;
	v.PaintGraphTooltip(context); v.SelectAllTooltipText();
	Check(v.m_tooltipTextReport == &v.m_graphReport && v.GetTooltipCopyText().find(TC("CPU\t25.0%")) != TString::npos, "pinned graph's report remains alive and copyable after paint");
	warm = context.measurements; copied = v.GetTooltipCopyText();
	v.PaintGraphTooltip(context); warm = context.measurements; v.PaintGraphTooltip(context);
	Check(warm == context.measurements && v.GetTooltipCopyText() == copied, "graph redraw retains selection and cached metrics");
	v.m_stats.cpuLoad = .5f; v.PaintGraphTooltip(context);
	Check(v.GetTooltipCopyText(true).find(TC("CPU\t50.0%")) != TString::npos, "new graph sample refreshes its report");
	v.m_activeProcessCount = 42; v.PaintActiveGraphTooltip(context); v.SelectAllTooltipText();
	Check(v.GetTooltipCopyText().find(TC("Processes\t42")) != TString::npos, "active-process graph uses the selectable renderer");

	// Process/session data use the same columns while keeping their compact layout.
	auto& session = v.m_traceView.sessions[0]; session.processors.emplace_back(); session.processors[0].processes.emplace_back();
	auto& process = session.processors[0].processes[0]; process.description = TC("Test.cpp"); process.application = TC("cl.exe"); process.stop = ~u64(0);
	v.m_processSelectedLocation = {0, 0, 0}; v.PaintProcessTooltip(context, MsToTime(1000)); v.SelectAllTooltipText();
	Check(v.GetTooltipCopyText().find(TC("Binary\tcl.exe")) != TString::npos, "process details are selectable");
	v.m_sessionSelectedIndex = 0; v.PaintSessionTooltip(context); v.SelectAllTooltipText();
	Check(v.GetTooltipCopyText().find(TC("Local")) != TString::npos, "session details are selectable");
	copied = v.GetTooltipCopyText(); session.disconnectTime = 1;
	v.PaintSessionTooltip(context);
	Check(v.GetTooltipCopyText() == copied, "live session changes cannot erase selected text before copying");
	v.m_tooltipSelectionStart = v.m_tooltipSelectionEnd = 0; v.PaintSessionTooltip(context);
	Check(v.GetTooltipCopyText(true).find(TC("was not received")) != TString::npos, "clearing selection applies pending session changes");

	// Exercise actual WorkHint coalescing; entry count can change without vector growth.
	auto& trace = v.m_traceView; trace.workTracks.emplace_back(); trace.workTracks[0].records.emplace_back();
	auto& work = trace.workTracks[0].records[0]; work.description = TC("Fetch files"); work.start = 0; work.stop = ~u64(0);
	trace.version = TraceVersion; trace.timeMultiplier = 1; trace.frequency = GetFrequency(); trace.strings.push_back(TStrdup(TC("ReceiveCas")));
	v.m_trace.m_activeWorkRecords.try_emplace(123, TraceReader::WorkRecordLocation{0,0});
	auto hint = [&]() {
		u8 buffer[64]; BinaryWriter writer(buffer, 0, sizeof(buffer)); writer.WriteByte(TraceType_WorkHint); writer.Write7BitEncoded(MsToTime(1000));
		writer.Write7BitEncoded(123); writer.Write7BitEncoded(0); writer.Write7BitEncoded(MsToTime(500));
		BinaryReader reader(buffer, 0, writer.GetPosition()); Check(v.m_trace.ReadTrace(trace, reader, ~u64(0)), "read work hint event");
	};
	hint(); v.m_workTrack = v.m_workIndex = 0; v.PaintWorkTooltip(context, MsToTime(1000)); v.SelectAllTooltipText();
	Check(v.GetTooltipCopyText().find(TC("ReceiveCas")) != TString::npos, "work details are selectable even without a visible lane");
	v.PaintWorkTooltip(context, MsToTime(1000)); warm = context.measurements; v.PaintWorkTooltip(context, MsToTime(1000));
	Check(warm == context.measurements, "work report is cached between trace changes");
	hint(); v.PaintWorkTooltip(context, MsToTime(2000));
	Check(v.GetTooltipCopyText(true).find(TC("ReceiveCas\t2\t")) == TString::npos, "work updates are held while their text is selected");
	v.m_tooltipSelectionStart = v.m_tooltipSelectionEnd = 0; v.PaintWorkTooltip(context, MsToTime(2000));
	Check(work.entries.size() == 1 && work.entries[0].count == 2 && v.GetTooltipCopyText(true).find(TC("ReceiveCas\t2\t")) != TString::npos, "coalesced work hints refresh cached counts");
	v.Reset();
	Check(!v.m_tooltipTextReport && v.m_workReport.rows.empty() && v.m_graphReport.rows.empty(), "reset releases all pinned report and selection state");
	puts("PASS: all tooltip types, column hit-testing, TSV copy, multiline offsets, scrollbar interaction, live duration remapping, graph/work caching and coalesced hints");
	return 0;
}
