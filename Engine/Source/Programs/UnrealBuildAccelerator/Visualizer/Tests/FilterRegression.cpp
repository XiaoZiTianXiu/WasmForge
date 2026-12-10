// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include "UbaTrace.h"

struct FilterContext : VisualizerBackend::PaintContext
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
	struct Bar { TraceView::BitmapCache* item; RECT rect; }; Vector<Bar> bars;
	void DrawCached(TraceView::BitmapCache& item, RECT rect, VisualizerBackend::Font&, RECT, const Function<void(PaintContext&)>&) override { bars.push_back({&item, rect}); }
	POINT GetCursorClientPos() override { return {1000, 430}; }
};

struct FilterBackend : HeadlessBackend
{
	FilterContext context;
	PaintContext* CreateContext(int, int) override { return &context; }
};

int wmain()
{
	TestLogger logger; FilterBackend backend;
	VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	Check(!config.FilterCompactView, "compact filtering defaults off");
	TraceView::Process sample; sample.description = TC("WorldPartition.generated.cpp");
	v.m_filterString = TC("world cpp"); Check(v.MatchesFilter(sample), "nonadjacent terms match case insensitively");
	v.m_filterString = TC(" cpp  world "); Check(v.MatchesFilter(sample), "term order and extra spaces do not matter");
	v.m_filterString = TC("world obj"); Check(!v.MatchesFilter(sample), "every term is required");
	sample.breadcrumbs = TC("Object compile"); Check(v.MatchesFilter(sample), "terms can span description and breadcrumbs");
	v.m_filterString = TC(""); Check(v.MatchesFilter(sample), "empty filter matches everything");
	TraceView::WorkRecord work; work.description = TC("World transfer"); work.entries.push_back({0, 0, TC("file.cpp")});
	v.m_filterString = TC("cpp world"); Check(v.MatchesFilter(work), "worker terms can span description and entries");
	v.m_filterString = TC("cpp missing"); Check(!v.MatchesFilter(work), "worker terms use AND");

	v.m_config.boxHeight = 14; v.m_config.AutoScaleHorizontal = false; v.m_config.showStatus = false;
	v.m_config.horizontalScaleValue = 1; v.m_config.showWorkers = true;
	v.m_clientWidth = 1100; v.m_clientHeight = 450;
	v.UpdateDefaultFont(); v.UpdateProcessFont();
	v.m_traceView.timeMultiplier = 1; v.m_traceView.version = TraceVersion;
	v.m_traceView.sessions.resize(3);
	for (u32 si = 0; si < 3; ++si)
	{
		v.m_trace.m_sessionIndexToSession.push_back(si);
		auto& session = v.m_traceView.sessions[si];
		session.name = TC("SESSION HEADER");
		session.processors.resize(4);
		for (u32 pi = 0; pi < 3; ++pi)
		{
			auto& process = session.processors[pi].processes.emplace_back();
			process.description = pi == 1 ? TC("World.generated.cpp") : TC("Unrelated.cpp");
			process.id = si * 10 + pi; process.start = MsToTime(1000); process.stop = MsToTime(2000); process.exitCode = 0;
		}
	}
	v.m_traceView.sessions[1].disconnectTime = MsToTime(3000);
	v.SyncSessionDisplay(); v.m_sessionDisplay[2].collapseOverride = 1;
	v.m_traceView.workTracks.resize(3);
	work.start = MsToTime(1000); work.stop = MsToTime(2000);
	v.m_traceView.workTracks[1].records.push_back(work);
	v.m_filterString = TC("world cpp");
	auto& context = backend.context;
	auto paint = [&]() { context.bars.clear(); context.drawnText.clear(); v.PaintAll(context, {0, 0, 1100, 450}); };
	paint();
	Check(context.bars.size() == 2, "default filtering retains session collapse policies");
	int normalHeight = v.m_contentHeight;
	Check(v.IsSessionCollapsed(1) && v.IsSessionCollapsed(2), "fixture covers disconnected and manually collapsed helpers");
	Check(v.GetSessionFilterMatchCount(0) == 2 && v.GetSessionFilterMatchCount(1) == 1 && v.GetSessionFilterMatchCount(2) == 1, "session counts include collapsed helpers and enabled coordinator worker matches");
	u32 headerCounts = 0;
	for (const auto& text : context.drawnText) headerCounts += text == TC("1 match") || text == TC("2 matches");
	Check(headerCounts == 3, "every expanded or collapsed header displays its match count");
	v.m_traceView.sessions[2].processors[1].processes[0].description = TC("Unrelated.cpp");
	context.drawnText.clear(); v.PaintSessionHeader(context, v.m_traceView.sessions[2], 2, 100);
	Check(v.GetSessionFilterMatchCount(2) == 0 && context.drawnText[1] == TC("0 matches"), "counts refresh when trace text changes, including zero matches");
	v.m_traceView.sessions[2].processors[1].processes[0].description = TC("World.generated.cpp");
	for (int width : {450, 1100})
	{
		v.m_clientWidth = width;
		int contentRight = v.PaintSessionFilterCount(context, 2, 100, width - 8);
		Check(contentRight < width - 60 && contentRight > 200, "match badge reserves header width even in narrow windows");
	}
	v.m_scrollPosX = -10000;
	Check(v.GetSessionFilterMatchCount(1) == 1, "header counts include matches outside the horizontal viewport");
	v.m_scrollPosX = 0;
	v.ToggleFilterCompactView(); paint();
	Check(context.bars.size() == 4, "compact filter shows all three session matches and matching worker");
	Check(v.m_contentHeight < normalHeight, "empty lanes, session gaps and headers disappear");
	for (const auto& text : context.drawnText) Check(text.find(TC("SESSION HEADER")) == TString::npos, "compact filter omits session headers");
	for (size_t i = 0; i < context.bars.size(); ++i)
	{
		auto& bar = context.bars[i];
		if (i) Check(bar.rect.top == context.bars[i-1].rect.top + 15, "matching rows stack with no empty lines or session gaps");
		Visualizer::HitTestResult hit;
		v.HitTest(hit, context, {bar.rect.left + 4, bar.rect.top + 3});
		if (hit.processSelected) Check(&v.m_traceView.GetProcess(hit.processLocation) == bar.item, "process hover identifies the exact painted match");
		else Check(hit.workSelected && &v.m_traceView.workTracks[hit.workTrack].records[hit.workIndex] == bar.item, "worker hover identifies the exact painted match");
	}
	Visualizer::HitTestResult checkbox;
	v.HitTest(checkbox, context, {v.m_filterCompactRect.left + 5, v.m_filterCompactRect.top + 5});
	Check(checkbox.buttonSelected == Visualizer::Button_FilterCompact, "compact checkbox is an interactive target");
	Visualizer::HitTestResult panelHit;
	v.HitTest(panelHit, context, {v.m_filterPanelRect.left + 2, v.m_filterPanelRect.top + 2});
	Check(!panelHit.processSelected && !panelHit.workSelected && panelHit.buttonSelected == ~0u, "filter panel background shields the timeline from hover and click targets");
	v.m_config.showFinishedProcesses = false; v.m_config.showProcessBars = false; paint();
	Check(context.bars.size() == 4, "compact search reveals finished matches even when process layers are hidden");
	v.m_config.showFinishedProcesses = true; v.m_config.showProcessBars = true;
	v.m_filterString = TC("no such match"); v.FilterChanged(); paint();
	Check(context.bars.empty(), "zero matches leave no process or worker rows");
	v.m_filterString = TC("world cpp"); v.FilterChanged();
	v.m_scrollPosY = -15; paint();
	for (auto& bar : context.bars)
	{
		if (bar.rect.top < v.GetSummaryHeight()) continue;
		Visualizer::HitTestResult hit; v.HitTest(hit, context, {bar.rect.left + 4, bar.rect.top + 3});
		Check(hit.processSelected || hit.workSelected, "scrolled compact matches retain hit targets");
	}
	v.m_filterString.clear(); v.FilterChanged(); paint();
	Check(!v.IsFilterCompactView() && v.m_config.FilterCompactView, "clearing search restores overview while keeping preference");
	Check(v.IsSessionCollapsed(1) && v.IsSessionCollapsed(2), "search never changes original collapse settings");
	for (const auto& text : context.drawnText) Check(text != TC("1 match") && text != TC("2 matches"), "clearing the filter removes header counts");
	v.m_filterString = TC("world cpp"); v.FilterChanged(); paint();
	Check(context.bars.size() == 4, "next search reuses compact preference");
	v.m_config.CompactView = false; paint();
	Check(context.bars.size() == 4, "compact filtering also works in the legacy session layout");
	for (const auto& text : context.drawnText) Check(text.find(TC("SESSION HEADER")) == TString::npos, "legacy session headers are hidden during compact search");
	v.m_config.CompactView = true;
	v.ToggleFilterCompactView(); paint();
	Check(context.bars.size() == 2, "turning compact filtering off restores original session visibility");
	v.m_config.CompactView = false; paint();
	headerCounts = 0; for (const auto& text : context.drawnText) headerCounts += text == TC("1 match") || text == TC("2 matches");
	Check(headerCounts == 3, "legacy session headers also display match counts");
	v.m_filterString.assign(400, 'x'); v.m_clientWidth = 450;
	v.PaintFilterPanel(context, 123);
	Check(v.m_filterPanelRect.left >= 0 && v.m_filterPanelRect.right <= 450 && v.m_filterCompactRect.right < v.m_filterPanelRect.right, "long filters keep the card and checkbox inside narrow windows");

	// Round-trip in a uniquely named temporary file, without touching user settings.
	wchar_t directory[MAX_PATH], filename[MAX_PATH];
	Check(GetTempPathW(MAX_PATH, directory) && GetTempFileNameW(directory, L"uba", 0, filename), "create temporary settings path");
	VisualizerConfig saved(filename); saved.FilterCompactView = true;
	Check(saved.Save(logger), "save compact preference");
	VisualizerConfig loaded(filename); Check(loaded.Load(logger) && loaded.FilterCompactView, "load compact preference");
	Check(DeleteFileW(filename) != 0, "remove test settings");
	puts("PASS: AND search, compact layout, hidden/collapsed sessions, worker entries, hit targets, scrolling, clearing and saved preference");
	return 0;
}

