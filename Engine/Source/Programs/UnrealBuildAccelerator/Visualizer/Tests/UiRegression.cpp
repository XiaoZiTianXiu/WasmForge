// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include "UbaTrace.h"

struct UiContext : VisualizerBackend::PaintContext
{
	VisualizerBackend::Font font; COLORREF color = 0;
	struct Draw { int x, y; TString text; };
	SIZE size{1100, 450}; int measurements = 0; Vector<TString> drawnText; Vector<Draw> draws;
	SIZE GetClientSize() override { return size; }
	void SetPen(PenHandle) override {} void SetBrush(BrushHandle) override {}
	void SetFont(const VisualizerBackend::Font& f, bool = false) override { font = f; }
	void SetTextColor(COLORREF c) override { color = c; }
	COLORREF GetTextColor() override { return color; }
	VisualizerBackend::Font& GetFont() override { return font; }
	void Text(int x, int y, StringView text, const RECT*) override { drawnText.emplace_back(text.data, text.count); draws.push_back({x, y, TString(text.data, text.count)}); }
	void FillRect(const RECT&, BrushHandle) override {}
	void Rectangle(int,int,int,int) override {} void Line(int,int,int,int) override {}
	void Polyline(u32,const Vector<POINT>&) override {} void PolyPolyline(const POINT*,const u32*,u32) override {}
	SIZE GetTextSize(StringView text) override { ++measurements; return {int(text.count) * 7, font.height}; }
	void DrawCached(TraceView::BitmapCache&, RECT, VisualizerBackend::Font&, RECT, const Function<void(PaintContext&)>&) override {}
	POINT GetCursorClientPos() override { return {1000, 430}; }
};

struct UiBackend : HeadlessBackend
{
	UiContext context;
	PaintContext* CreateContext(int, int) override { return &context; }
};

static void TestGraphHeight(const tchar* trace)
{
	TestLogger logger; UiBackend backend; UiContext context;
	VisualizerConfig config(TC("")); config.showStatus = false; config.boxHeight = 14;
	Visualizer v(config, logger, backend);
	v.m_clientWidth = 1100; v.m_clientHeight = 1000;
	context.size = backend.context.size = {1100, 1000};
	v.UpdateDefaultFont(); v.UpdateProcessFont();
	v.m_fileName.Append(trace); Check(v.NewTrace(0, false), "load graph fixture");
	float horizontalScale = v.m_config.horizontalScaleValue;
	Vector<POINT> originalPoints;
	u64 sampleTime = 0; u32 processId = 0;
	for (int height : {24, 48, 80, 128, 192, 24})
	{
		v.SetGraphHeight(height);
		v.PaintAll(context, {0, 0, 1100, 1000});
		Check(v.GetGraphHeight() == height && v.m_config.horizontalScaleValue == horizontalScale && v.m_config.boxHeight == 14, "graph height is independent of timeline and process zoom");
		auto& graph = v.m_sessionDisplay[0].graphs[3 * 1024];
		Check(graph.height == height && graph.points.size() > 1, "graph geometry cache incorporates height");
		if (originalPoints.empty()) originalPoints = graph.points;
		Check(graph.points.size() == originalPoints.size(), "height change retains time samples");
		for (size_t i = 0; i < graph.points.size(); ++i) Check(graph.points[i].x == originalPoints[i].x, "graph remains horizontally aligned with the process lanes");
		int top = v.GetSummaryHeight() + v.m_sessionStepY;
		Visualizer::HitTestResult hit; v.HitTest(hit, context, {200, top + height / 2});
		Check(hit.statsSelected && hit.stats.sessionIndex == 0, "resource hover covers the resized graph");
		if (!sampleTime) sampleTime = hit.stats.sampleTime;
		Check(hit.stats.sampleTime == sampleTime, "graph resizing preserves the hovered time");
		Visualizer::HitTestResult process; v.HitTest(process, context, {200, top + height + 2});
		Check(process.processSelected, "process hit targets move below the resized graph");
		u32 id = v.m_traceView.GetProcess(process.processLocation).id;
		if (!processId) processId = id;
		Check(id == processId, "same underlying process remains selectable after graph resize");
		const auto* cachedPoints = graph.points.data(); v.PaintAll(context, {0, 0, 1100, 1000});
		Check(graph.points.data() == cachedPoints, "unchanged graph reuses its geometry");
	}
	v.SetGraphHeight(-100); Check(v.GetGraphHeight() == 24, "graph minimum clamp");
	v.SetGraphHeight(10000); Check(v.GetGraphHeight() == 192, "graph maximum clamp");
	puts("PASS: graph-height presets/clamps, geometry cache, horizontal alignment and graph/process hit targets");
}

static void TestStructuredSummary()
{
	using Kind = SessionSummary::Kind;
	using Unit = SessionSummary::Unit;
	using Accuracy = SessionSummary::Accuracy;
	TestLogger logger; UiBackend backend; UiContext context;
	VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	v.UpdateDefaultFont(); v.UpdateProcessFont();
	v.m_traceView.sessions.emplace_back();
	v.m_trace.m_sessionIndexToSession.push_back(0);
	v.m_traceView.timeMultiplier = 1;
	v.m_traceView.version = TraceVersion;
	auto& session = v.m_traceView.sessions[0];
	session.name = TC("helper-01");
	session.infos.push_back({TC("CPU:32 @ 2.9GHz Mem:256gb Cas:0b/42.9gb Zone:us-east-1c (fortnite-main)"), {}});
	const tchar* lines[] = {
		TC("  ------- Detours stats summary -------"), TC("  Total              53954     91.7s"),
		TC("  WaitOnResponse     51833     19.0s"), TC("  Host                         17.2s"), TC(""),
		TC("  CreateFile           34706    <1ms"), TC(""), TC("  Startup Time                5.6s"),
		TC("  EpicClang-cl.exe       411    7139.8s"), TC(""),
		TC("  ------- Session stats summary -------"), TC("  MappingBuffer         1    241.4mb"),
		TC("  Remote processes returned     0"),
		TC("  ------- Storage stats summary -------"), TC("  ReceiveCas       20144    11.7s"),
		TC("     Bytes Raw/Comp    318.6gb    78.8gb"), TC("     Decompress        24    0ms"),
		TC("  ----- Uba server stats summary ------"), TC("  WorkerCount     192/192"),
		TC("  SendSize Set/Max     262.1kb    262.1kb"), TC("  RecvTotal       829866    78.8gb"),
		TC("  ----- Kernel stats summary ------"), TC("  WriteFile       41    91ms"), TC("     Bytes    90.0mb"),
		TC("  Future extension: preserve this diagnostic verbatim"), TC("  Mystery    2    3"),
		TC("  TooLarge    18446744073709551616"), TC("  TooLargeBytes    999999999999999999tb"),
		TC("  BadUnit    4furlongs"), TC("  BrokenNumber    4..2ms"), TC(""),
		TC("  LongFunctionIdentifierWithNoPadding 13 2ms")
	};
	u8 data[65536]; BinaryWriter writer(data, 0, sizeof(data));
	writer.WriteByte(TraceType_SessionSummary); writer.Write7BitEncoded(0); writer.WriteU32(0);
	Trace::WriteSummaryText(writer, [&](Logger& output) { for (auto line : lines) output.Log(LogEntryType_Info, ToView(line)); });
	BinaryReader reader(data, 0, writer.GetPosition());
	Check(v.m_trace.ReadTrace(v.m_traceView, reader, ~u64(0)), "legacy summary passes through real writer and trace reader");
	Check(session.summary.size() == sizeof(lines) / sizeof(lines[0]) && session.summaryData.rows.size() == session.summary.size(), "every summary line survives in raw and structured forms");
	for (size_t i = 0; i < session.summary.size(); ++i) Check(session.summary[i] == lines[i], "raw clipboard text is unmodified");
	auto find = [&](const tchar* name) -> const SessionSummary::Row& {
		for (auto& row : session.summaryData.rows) if (row.name == name) return row;
		Check(false, "expected summary row exists"); return session.summaryData.rows[0];
	};
	Check(find(TC("Detours")).kind == Kind::Section && find(TC("Uba server")).kind == Kind::Section, "section headings lose decoration, not identity");
	auto& create = find(TC("CreateFile"));
	Check(create.values.size() == 2 && create.values[0].unit == Unit::Count && create.values[0].value == 34706 && create.values[0].accuracy == Accuracy::Exact, "function name and exact call count retained");
	Check(create.values[1].unit == Unit::Nanoseconds && create.values[1].value == 1000000 && create.values[1].accuracy == Accuracy::LessThan && FormatSummaryValue(create.values[1]) == TC("<1ms"), "less-than timing remains a bound, not a measured millisecond");
	Check(find(TC("Host")).values[0].unit == Unit::Nanoseconds && find(TC("Host")).values[0].value == 17200000000ull, "time-only row is not misidentified as a count");
	Check(find(TC("MappingBuffer")).values[1].value == 241400000 && find(TC("MappingBuffer")).values[1].accuracy == Accuracy::Rounded, "legacy bytes use decimal units and retain rounding");
	Check(find(TC("Remote processes returned")).values[0].value == 0, "explicit zero values are not hidden");
	auto& raw = find(TC("Bytes Raw/Comp"));
	Check(raw.indent == 1 && raw.values[0].name == TC("raw") && raw.values[1].name == TC("compressed") && raw.values[0].value == 318600000000ull, "raw/compressed fields remain distinct and nested");
	Check(find(TC("WorkerCount")).values[0].name == TC("maxCreated") && find(TC("WorkerCount")).values[1].name == TC("maxAllowed"), "worker pair keeps its actual maximum semantics");
	Check(find(TC("SendSize Set/Max")).values[0].name == TC("set") && find(TC("RecvTotal")).values[1].unit == Unit::Bytes, "send limits and received bytes are not duration columns");
	for (auto name : {TC("Mystery    2    3"), TC("TooLarge    18446744073709551616"), TC("TooLargeBytes    999999999999999999tb"), TC("BadUnit    4furlongs"), TC("BrokenNumber    4..2ms"), TC("LongFunctionIdentifierWithNoPadding 13 2ms")})
		Check(find(name).kind == Kind::Text, "ambiguous or unsupported lines remain intact");
	Check(session.summaryData.rows[4].kind == Kind::Gap && session.summaryData.rows[6].kind == Kind::Gap, "Detours groups retain intentional gaps");
	v.m_sessionSelectedIndex = 0; v.PaintSessionTooltip(context);
	Check(v.m_sessionReport.layoutWidth < 560 && v.m_sessionReport.rows[1].label == TC("CPU") && v.m_sessionReport.rows[2].label == TC("Memory") && v.m_sessionReport.rows[3].label == TC("Cache") && v.m_sessionReport.rows[4].label == TC("Zone"), "machine info uses separate labelled fields");
	int measurements = context.measurements; auto rows = v.m_sessionReport.rows.data();
	v.m_selectionPinned = true; v.m_tooltipScroll = 100; v.PaintSessionTooltip(context);
	Check(rows == v.m_sessionReport.rows.data() && measurements == context.measurements, "warm pinned/scrolling summary does not parse or remeasure");
	context.size.cx = 240; v.PaintSessionTooltip(context);
	Check(v.m_sessionReport.layoutWidth <= 224, "summary fits narrow viewport");
	TString info; for (auto& part : v.m_sessionReport.layoutRows[4].value) info += part;
	Check(info == TC("us-east-1c (fortnite-main)"), "wrapped machine field value is lossless");
	context.size.cx = 1100;
	// A model populated directly, with no legacy strings, uses exactly the same UI.
	session.summary.clear(); session.summaryData.rows.clear();
	SessionSummary::Row direct; direct.kind = Kind::Metric; direct.name = TC("CreateFile");
	direct.values.push_back({TC("count"), Unit::Count, 18446744073709551615ull});
	direct.values.push_back({TC("time"), Unit::Nanoseconds, 25000000});
	session.summaryData.rows.push_back(std::move(direct)); ++session.summaryData.revision;
	v.PaintSessionTooltip(context);
	bool directRendered = false;
	for (auto& row : v.m_sessionReport.rows) directRendered |= row.label == TC("CreateFile") && row.value == TC("18446744073709551615") && row.time == TC("25ms");
	Check(directRendered, "direct structured data needs no text parser or fabricated log lines");
	SessionSummary::Value bound{TC("time"), Unit::Nanoseconds, 500000, Accuracy::LessThan};
	Check(FormatSummaryValue(bound) == TC("<500us"), "direct sub-millisecond bound does not acquire double less-than or lose precision");
	// Late cache summaries are appended only to the coordinator's report.
	BinaryWriter cache(data, 0, sizeof(data)); cache.WriteByte(TraceType_CacheSummary); cache.Write7BitEncoded(0);
	Trace::WriteSummaryText(cache, [&](Logger& output) { output.Info(TC("----- Cache stats summary -----")); output.Info(TC("CacheLookups    7")); });
	BinaryReader cacheReader(data, 0, cache.GetPosition());
	Check(v.m_trace.ReadTrace(v.m_traceView, cacheReader, ~u64(0)), "cache text enters the same structured adapter");
	v.PaintSessionTooltip(context); bool cacheVisible = false;
	for (auto& row : v.m_sessionReport.rows) cacheVisible |= row.label == TC("CacheLookups");
	Check(cacheVisible, "late cache summary invalidates coordinator report");
	v.m_traceView.sessions.emplace_back(); v.m_sessionSelectedIndex = 1; v.m_traceView.finished = false;
	v.PaintSessionTooltip(context);
	for (auto& row : v.m_sessionReport.rows) Check(row.label != TC("CacheLookups"), "coordinator cache does not leak into helper summary");
	Check(v.m_sessionReport.rows.back().label == TC("Session summary is available when the session finishes"), "running helper has explicit pending state");
	v.m_traceView.sessions[1].disconnectTime = 1; v.PaintSessionTooltip(context);
	Check(v.m_sessionReport.rows.back().label == TC("Session summary was not received"), "disconnect invalidates pending summary message");
	v.Reset(); Check(v.m_sessionReport.rows.empty(), "trace/replay reset drops cached summary layout");
	v.m_traceView.Clear(); Check(v.m_traceView.sessions.empty() && v.m_traceView.cacheSummaries.empty(), "trace clear owns and discards summary data");
	puts("PASS: legacy-to-structured summary, exact identifiers, typed/bounded/rounded values, unknown text, direct-data rendering, cached layout, late updates and reset");
}

int wmain(int argc, wchar_t** argv)
{
	Check(argc > 1, "trace argument");
	TestLogger logger; UiBackend backend; UiContext context;
	VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	v.m_clientWidth = 1100; v.m_clientHeight = 450; v.UpdateDefaultFont(); v.UpdateProcessFont();
	v.m_fileName.Append(argv[1]); Check(v.NewTrace(1, false), "open cache fixture");
	StringBuffer<> cache;
	v.SetReplayPosition(MsToTime(1000)); v.UpdateTrace();
	Check(!v.m_traceView.GetCacheStatus(cache.Clear()), "zero scheduler counters do not show Cache");
	v.SetReplayPosition(MsToTime(3000)); v.UpdateTrace();
	Check(v.m_traceView.GetCacheStatus(cache.Clear()) && cache.Contains(TC("Hits 12 Misses 3")), "nonzero cache counters show authoritative header values");
	Check(v.m_traceView.cacheActivityObserved, "first cache interaction is latched by reader");
	v.m_traceView.statusMap[(1ull << 32) | 6].text = TC("Hits 0 Misses 0");
	Check(v.m_traceView.GetCacheStatus(cache.Clear()), "cache remains visible after later zero counters");
	// Legacy trace columns were sized for fixed-width text. The modern proportional
	// status block must use a measured shared stop instead of letting values drift.
	v.m_traceView.statusMap.clear();
	v.m_traceView.statusMap[(10ull << 32) | 1].text = TC("Horde");
	v.m_traceView.statusMap[(10ull << 32) | 6].text = TC("Done");
	v.m_traceView.statusMap[(11ull << 32) | 1].text = TC("SharedMemory");
	v.m_traceView.statusMap[(11ull << 32) | 7].text = TC("2.6gb/44.2gb (2)");
	context.draws.clear(); v.PaintSummary(context);
	int doneX = -1, memoryX = -1, hordeY = -1, memoryY = -1;
	for (auto& draw : context.draws)
	{
		if (draw.text == TC("Done")) { doneX = draw.x; hordeY = draw.y; }
		if (draw.text == TC("2.6gb/44.2gb (2)")) { memoryX = draw.x; memoryY = draw.y; }
	}
	Check(doneX > 0 && doneX == memoryX, "common status values share one stable column with a proportional font");
	Check(doneX >= 5 + 9 * v.m_defaultFont.height, "compact status tables leave a generous tab stop between labels and values");
	Check(memoryY - hordeY == v.m_defaultFont.height + 2, "status rows retain a stable vertically aligned baseline");
	v.m_traceView.statusMap.erase((11ull << 32) | 1);
	v.m_traceView.statusMap.erase((11ull << 32) | 7);
	context.draws.clear(); v.PaintSummary(context);
	int doneOnlyX = -1; for (auto& draw : context.draws) if (draw.text == TC("Done")) doneOnlyX = draw.x;
	Check(doneOnlyX == doneX, "status value column does not move when a longer row disappears");
	Check(v.Seek(MsToTime(500)), "seek before cache activity");
	Check(!v.m_traceView.GetCacheStatus(cache.Clear()), "seeking resets cache visibility");
	// Exercise actual wire events for write-only and lookup-only caches, without a stats row.
	v.m_traceView.statusMap.clear();
	u8 data[512]; BinaryWriter writer(data, 0, sizeof(data));
	writer.WriteByte(TraceType_CacheBeginWrite); writer.Write7BitEncoded(0); writer.Write7BitEncoded(1001);
	BinaryReader reader(data, 0, writer.GetPosition());
	Check(v.m_trace.ReadTrace(v.m_traceView, reader, ~u64(0)), "read cache write event");
	Check(v.m_traceView.GetCacheStatus(cache.Clear()) && cache.Contains(TC("writes")), "write-only cache is visible");
	v.m_traceView.cacheWrites.clear(); v.m_traceView.cacheActivityObserved = false;
	BinaryWriter fetch(data, 0, sizeof(data)); fetch.WriteByte(TraceType_CacheBeginFetch); fetch.Write7BitEncoded(0); fetch.Write7BitEncoded(900001); fetch.WriteString(TCV("Cache lookup"));
	BinaryReader fr(data, 0, fetch.GetPosition()); Check(v.m_trace.ReadTrace(v.m_traceView, fr, ~u64(0)), "read lookup event");
	Check(v.m_traceView.GetCacheStatus(cache.Clear()), "lookup shows Cache before it finishes");
	// Separate targets: whole header toggles, info only opens details, link only opens URL.
	v.m_config.showActiveProcesses = false;
	int top = v.GetSummaryHeight();
	auto hit = [&](int x, int y) { Visualizer::HitTestResult r; v.HitTest(r, context, {x,y}); return r; };
	auto header = hit(400, top + 10);
	Check(header.sessionCollapseSelected && !header.sessionInfoSelected && header.hyperLink.empty(), "header is a collapse target, never a hyperlink");
	auto info = v.GetSessionInfoRect(top); auto ih = hit(info.left+5, info.top+5);
	Check(ih.sessionInfoSelected && !ih.sessionCollapseSelected && ih.hyperLink.empty(), "info target is independent");
	auto link = v.GetSessionLinkRect(0, top); auto lh = hit(link.left+2, link.top+2);
	Check(!lh.sessionInfoSelected && !lh.sessionCollapseSelected && !lh.hyperLink.empty(), "link icon exclusively owns client URL");
	Check(link.left > info.right && link.bottom - link.top < v.m_defaultFont.height, "optional worker link follows the name with an icon shorter than the text");
	v.m_sessionDisplay.clear(); // Use a fresh arrival history, not the future sessions retained across the earlier replay seek.
	v.m_traceView.sessions.emplace_back(); v.SyncSessionDisplay();
	v.SetAllSessionsCollapsed(true); Check(!v.IsSessionCollapsed(0) && v.IsSessionCollapsed(1), "collapse all excludes coordinator");
	v.ToggleSession(0); v.SetAllSessionsCollapsed(false);
	Check(v.IsSessionCollapsed(0) && !v.IsSessionCollapsed(1), "expand helpers preserves a manually collapsed coordinator");
	v.ToggleSession(0);
	v.SetCollapseNewHelpers(true); Check(!v.IsSessionCollapsed(1), "new-helper default does not alter existing helper");
	v.m_traceView.sessions.emplace_back(); v.SyncSessionDisplay();
	Check(v.IsSessionCollapsed(2) && !v.IsSessionCollapsed(0), "new helpers start collapsed, coordinator does not");
	v.ToggleSession(2); Check(!v.IsSessionCollapsed(2), "manual expansion wins over arrival default");
	v.SetCollapseNewHelpers(false); v.m_traceView.sessions.emplace_back(); v.SyncSessionDisplay();
	Check(!v.IsSessionCollapsed(3), "new-helper option can be turned off");
	// Build from typed stats, including count/time/bytes semantics and raw/compressed byte fields.
	TooltipReport report; ProcessStats ps; ps.hostTotalTime = 10; ps.createFile.count = 7; ps.createFile.time = 100; ps.cpuTime = 200; ps.peakMemory = 1024;
	report.AddStats(ps, 1000);
	KernelStats ks; ks.writeFile.count = 3; ks.writeFile.time = 50; ks.writeFile.bytes = 2048; report.AddStats(ks, 1000);
	bool calls = false, bytes = false;
	for (auto& row : report.rows) { if (row.label == TC("CreateFile")) calls = row.value == TC("7") && !row.time.empty(); if (row.label == TC("WriteFile")) bytes = row.value == TC("3") && !row.time.empty() && !row.bytes.empty(); }
	Check(calls && bytes, "typed statistics retain semantic columns");
	bool summaryGap = false, lifecycleGap = false;
	for (size_t i = 0; i < report.rows.size(); ++i)
	{
		auto& row = report.rows[i];
		Check(row.label != TC("Operation"), "redundant column heading removed");
		if (row.label == TC("Host") && i + 1 < report.rows.size()) summaryGap = report.rows[i+1].kind == TooltipReport::Spacer;
		if (row.label == TC("Startup time") && i) lifecycleGap = report.rows[i-1].kind == TooltipReport::Spacer;
	}
	Check(summaryGap && lifecycleGap, "Detours summary, operations and lifecycle keep their separating gaps");
	report.Add(TooltipReport::Text, TCV("A long diagnostic line that wraps without dropping any of its information.\nSecond line."));
	v.PaintTooltipReport(context, report);
	Check(report.layoutRows.size() == report.rows.size() && report.layoutHeight > 0, "tooltip layout is cached");
	auto previous = report.tops.data(); v.PaintTooltipReport(context, report); Check(previous == report.tops.data(), "warm tooltip does not rebuild wrapped layout");
	TooltipReport compact;
	compact.Add(TooltipReport::Title, TCV("Internationalization.h.cpp [VerifyTrustedWio]"));
	compact.Add(TooltipReport::Pair, TCV("Binary"), TCV("whyinclude.exe"));
	compact.Add(TooltipReport::Pair, TCV("Started"), TCV("198ms (2026-08-31 12:52:08)"));
	compact.durationRow = int(compact.rows.size()); compact.Add(TooltipReport::Pair, TCV("Duration"), TCV("2.6s"));
	compact.Add(TooltipReport::Section, TCV("Process resources"));
	compact.Add(TooltipReport::Pair, TCV("Peak process memory (Windows)"), TCV("639.8mb"));
	compact.Add(TooltipReport::Section, TCV("Detours"));
	compact.Add(TooltipReport::Stat, TCV("RegisterCreateWrite"), TCV("164"), TCV("25ms"));
	v.PaintTooltipReport(context, compact);
	Check(compact.layoutWidth < 400 && compact.statWidths[3] == 0, "tooltip sizes to content without a phantom bytes column");
	Check(compact.layoutRows[1].valueOffset < compact.layoutRows[5].valueOffset, "identity and resource pairs size independently");
	Check(compact.tops[2] - compact.tops[1] == v.m_tooltipFont.height + 1, "compact rows retain full font height plus one pixel");
	int measurements = context.measurements;
	compact.rows[compact.durationRow].value = TC("3m12s"); context.drawnText.clear();
	v.PaintTooltipReport(context, compact);
	Check(context.measurements == measurements, "warm compact tooltip does not remeasure or rebuild columns");
	bool liveDuration = false; for (auto& text : context.drawnText) liveDuration |= text == TC("3m12s");
	Check(liveDuration, "cached layout still draws the current running duration");
	context.size.cx = 240; v.PaintTooltipReport(context, compact);
	Check(compact.layoutWidth <= 224 && compact.layoutRows[5].label.size() > 1, "narrow tooltip wraps long resource labels instead of clipping them");
	for (size_t i : {size_t(1), size_t(2), size_t(5)})
	{
		TString label, value;
		for (auto& part : compact.layoutRows[i].label) label += part;
		for (auto& part : compact.layoutRows[i].value) value += part;
		Check(label == compact.rows[i].label && value == compact.rows[i].value, "wrapped pairs retain all text");
	}
	context.size.cx = 1100;
	compact.Add(TooltipReport::Stat, TCV("ReadFile"), TCV("7"), TCV("2ms"), TCV("18.4kb"));
	v.PaintTooltipReport(context, compact);
	Check(compact.statWidths[3] > 0 && compact.layoutWidth < 560, "bytes column appears only when populated");
	puts("PASS: cache gating/events/reset; independent header/info/link targets; helper-only collapse and new-arrival policy; report grouping without headings; cached layout");
	TestStructuredSummary();
	TestGraphHeight(argv[1]);
	return 0;
}
