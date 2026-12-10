// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Reuse the headless controller harness; the fixture replay entry point is not run here.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#include <cmath>
#undef wmain

struct PanelContext : VisualizerBackend::PaintContext
{
	VisualizerBackend::Font font;
	COLORREF color = 0;
	float opacity = 1, minimumLabelAlpha = 1;
	int labels = 0, rectangles = 0, watermarkDraws = 0, hordeY = -1;
	struct AlertDraw { TString text; RECT bar; BrushHandle brush; COLORREF color; };
	Vector<AlertDraw> alerts;
	Vector<TString> textDraws;
	BrushHandle lastFill = nullptr;
	SIZE GetClientSize() override { return {1100, 450}; }
	void SetPen(PenHandle) override {}
	void SetBrush(BrushHandle) override {}
	void SetFont(const VisualizerBackend::Font& value, bool = false) override { font = value; }
	void SetTextColor(COLORREF value) override { color = value; }
	COLORREF GetTextColor() override { return color; }
	VisualizerBackend::Font& GetFont() override { return font; }
	void Text(int, int y, StringView text, const RECT*) override { textDraws.emplace_back(text.data, text.count); if (text.StartsWith(TCV("Horde"))) hordeY = y; }
	void TextInBar(int, const RECT& bar, StringView text, const RECT* = nullptr) override
	{
		if (text.Equals(TCV("View")) || text.Equals(TCV("?"))) return; // Header, not process labels.
		TString value(text.data, text.count);
		if (value.find(TC("KILLING")) == 0 || value.find(TC("RECENT KILL")) == 0 || value.find(TC("THROTTLING")) == 0) { alerts.push_back({value, bar, lastFill, color}); return; }
		if (text.Equals(TC("In Progress")) || text.Equals(TC("Success")) || text.Equals(TC("Error")) || text.Equals(TC("Paused")) || text.Equals(TC("Incomplete")) || text.Equals(TC("Cancelled"))) { ++watermarkDraws; return; }
		textDraws.push_back(value);
		++labels; minimumLabelAlpha = Min(minimumLabelAlpha, opacity);
	}
	void FillRect(const RECT&, BrushHandle brush) override { lastFill = brush; }
	void FillRectF(float, float, float, float, BrushHandle, float = 1) override { ++rectangles; }
	void SetTextOpacity(float value) override { opacity = value; }
	void Rectangle(int, int, int, int) override {}
	void Line(int, int, int, int) override {}
	void Polyline(u32, const Vector<POINT>&) override {}
	void PolyPolyline(const POINT*, const u32*, u32) override {}
	SIZE GetTextSize(StringView value) override { return {int(value.count) * 6, font.height}; }
	void DrawCached(TraceView::BitmapCache&, RECT, VisualizerBackend::Font&, RECT, const Function<void(PaintContext&)>&) override {}
	POINT GetCursorClientPos() override { return {-1, -1}; }
};

struct PanelBackend : HeadlessBackend
{
	PanelContext context;
	int watermarkFonts = 0;
	FontHandle CreateWatermarkFont(int height) override { ++watermarkFonts; return nullptr; }
	PaintContext* CreateContext(int, int) override { return &context; }
};

int wmain()
{
	TestLogger logger;
	PanelBackend backend;
	VisualizerConfig config(TC(""));
	Visualizer view(config, logger, backend);
	auto& settings = view.m_config;
	view.m_panelAnimationsAllowed = true; // Exercise animation math without a native timer/backend.
	view.m_clientWidth = 1100; view.m_clientHeight = 450;
	view.UpdateDefaultFont(); view.UpdateProcessFont();
	bool layers[Visualizer::VisualizerFlag_Count];
	memcpy(layers, &settings.showProgress, sizeof(layers));
	view.SetActiveWorkView(true);
	Check(settings.ActiveWorkView && !view.IsCompactView(), "panel is an explicit separate view");
	Check(memcmp(layers, &settings.showProgress, sizeof(layers)) == 0, "entering panel preserves overview layers");
	view.SetActiveWorkView(false);
	Check(memcmp(layers, &settings.showProgress, sizeof(layers)) == 0, "returning to overview restores untouched layers");
	view.SetActiveWorkView(true);
	view.m_traceView.finished = false;
	view.m_replay = 1;
	view.SetReplayPosition(MsToTime(10000));
	view.m_traceView.sessions.emplace_back();
	auto& processes = view.m_traceView.sessions[0].processors.emplace_back().processes;
	for (u32 i = 0; i < 2000; ++i)
	{
		auto& process = processes.emplace_back();
		process.id = i + 1; process.start = MsToTime(i % 2); process.stop = ~u64(0); // Includes equal-start ties.
		process.description = TC("Module.Core.cpp [Compile (x64)]");
		view.m_trace.m_activeProcesses[i + 1] = {0, 0, i};
	}
	u64 now = GetTime();
	view.SyncActiveWorkView(now, false);
	Check(view.m_panelOrder.size() == 2000, "all simultaneous processes retained, including tied starts");
	Check(view.m_panelOrder.back()->y + view.m_panelOrder.back()->height <= 450 - view.GetTimelineHeight(), "dense fractional rows fit the panel");
	u32 idleIndex = u32(processes.size());
	processes.emplace_back(); processes[idleIndex].id = 2001; processes[idleIndex].start = MsToTime(2); processes[idleIndex].stop = ~u64(0); processes[idleIndex].isIdle = true;
	u32 staleIndex = u32(processes.size());
	processes.emplace_back(); // Default zero-valued process retained by a stale active-map location.
	view.m_trace.m_activeProcesses[2001] = {0, 0, idleIndex};
	view.m_trace.m_activeProcesses[2002] = {0, 0, staleIndex};
	view.SyncActiveWorkView(now, false);
	Check(view.m_panelOrder.size() == 2000 && !view.m_panelRows.count(2001u) && !view.m_panelRows.count(2002u), "waiting-for-work and stale stopped processes are absent from Active Work lanes");
	processes[idleIndex].isIdle = false; processes[idleIndex].description = TC("Module.New.cpp [Compile]");
	view.SyncActiveWorkView(now, false);
	Check(view.m_panelOrder.size() == 2001 && view.m_panelRows.count(2001u), "reused worker reappears when it receives active work");
	processes[idleIndex].isIdle = true; view.SyncActiveWorkView(now, false); view.m_trace.m_activeProcesses.erase(2001); view.m_trace.m_activeProcesses.erase(2002);
	Check(view.m_panelOrder.size() == 2000 && !view.m_panelRows.count(2001u), "process disappears again when it returns to waiting-for-work mode");
	view.PaintActiveWorkView(backend.context);
	Check(backend.context.labels == 0, "dense rows skip text layout/drawing entirely");
	Check(backend.context.watermarkDraws == 1 && backend.context.rectangles == 2000, "watermark and dense bars share the canvas");
	int fonts = backend.watermarkFonts;
	view.PaintActiveWorkView(backend.context);
	Check(fonts == backend.watermarkFonts, "warm frames reuse watermark font and measurements");
	Check(view.GetPanelWatermarkText().Equals(TC("In Progress")), "running status watermark");
	view.m_autoScroll = true;
	Check(view.WantsPanelMotion(), "live autofit enables presentation ticks");
	u64 position = MsToTime(3600000), start = MsToTime(1500100);
	auto transform = view.GetPanelTimeTransform(position);
	auto nextTransform = view.GetPanelTimeTransform(position + MsToTime(16));
	double movement = transform.ToX(start) - nextTransform.ToX(start);
	Check(movement > 0 && movement < 1, "autofit advances at subpixel precision between reader updates");
	Check(fabs((transform.ToX(start) - transform.offset) / transform.pixelsPerTick - double(start)) < 1, "hit-test and render transforms are invertible to a trace tick");
	view.m_paused = true; Check(!view.WantsPanelMotion(), "paused view has no continuous presentation work"); view.m_paused = false;
	view.m_paused = true; Check(view.GetPanelWatermarkText().Equals(TC("Paused")), "paused replay is not reported as finished"); view.m_paused = false;
	float oldY = view.m_panelRows[3].y;
	view.m_trace.m_activeProcesses.erase(1);
	view.SyncActiveWorkView(now, true);
	Check(view.m_panelAnimationActive, "departure starts a bounded transition");
	Check(view.m_panelRows[3].y == oldY, "surviving process does not jump at removal");
	view.AdvancePanelAnimation(now + MsToTime(110));
	Check(view.m_panelRows[3].y < oldY && view.m_panelRows[3].y > view.m_panelRows[3].targetY, "surviving process slides through intermediate positions");
	Check(view.m_panelRows[1].opacity > 0 && view.m_panelRows[1].opacity < 1, "departing process fades out");
	view.AdvancePanelAnimation(now + MsToTime(240));
	Check(!view.m_panelAnimationActive && view.m_panelRows.count(1u) == 0, "transition settles and removes departed state");
	for (u32 i = 32; i <= 2000; ++i) view.m_trace.m_activeProcesses.erase(i);
	now += MsToTime(300);
	view.SyncActiveWorkView(now, true);
	float beforeHeight = view.m_panelRows[3].height;
	view.AdvancePanelAnimation(now + MsToTime(110));
	Check(view.m_panelRows[3].height > beforeHeight && view.m_panelRows[3].height < view.m_panelRows[3].targetHeight, "heights grow continuously instead of bucket steps");
	view.AdvancePanelAnimation(now + MsToTime(240));
	view.AdvancePanelAnimation(now + MsToTime(330));
	view.PaintActiveWorkView(backend.context);
	Check(backend.context.labels > 0 && backend.context.minimumLabelAlpha > 0 && backend.context.minimumLabelAlpha < 1, "labels fade in at the readable-height boundary");
	Check(backend.context.opacity == 1, "text opacity restored after panel paint");
	view.AdvancePanelAnimation(now + MsToTime(430));
	backend.context.labels = 0; backend.context.minimumLabelAlpha = 1;
	view.PaintActiveWorkView(backend.context);
	Check(backend.context.labels > 0 && backend.context.minimumLabelAlpha == 1 && !view.m_panelAnimationActive, "readable labels finish fading to full brightness and stop animating");
	settings.maxActiveProcessHeight = 10;
	view.SyncActiveWorkView(now + MsToTime(450), false);
	backend.context.labels = 0; backend.context.minimumLabelAlpha = 1;
	view.PaintActiveWorkView(backend.context);
	Check(backend.context.labels > 0 && backend.context.minimumLabelAlpha == 1, "ten-pixel bars use fully visible compact text, not a height-based partial fade");
	settings.maxActiveProcessHeight = 9;
	view.SyncActiveWorkView(now + MsToTime(460), false);
	backend.context.labels = 0;
	view.PaintActiveWorkView(backend.context);
	Check(backend.context.labels == 0, "below the compact readability threshold text is omitted");
	settings.maxActiveProcessHeight = 10;
	view.SyncActiveWorkView(now + MsToTime(500), true);
	view.AdvancePanelAnimation(now + MsToTime(740));
	view.AdvancePanelAnimation(now + MsToTime(830));
	backend.context.labels = 0; backend.context.minimumLabelAlpha = 1;
	view.PaintActiveWorkView(backend.context);
	Check(backend.context.labels > 0 && backend.context.minimumLabelAlpha > 0 && backend.context.minimumLabelAlpha < 1, "compact labels fade in with time at a fixed ten-pixel height");
	view.AdvancePanelAnimation(now + MsToTime(930));
	backend.context.labels = 0; backend.context.minimumLabelAlpha = 1;
	view.PaintActiveWorkView(backend.context);
	Check(backend.context.labels > 0 && backend.context.minimumLabelAlpha == 1 && !view.m_panelAnimationActive, "compact labels reach full opacity without any further height increase");
	now += MsToTime(1000);
	settings.AnimateActiveWork = false;
	view.m_trace.m_activeProcesses.erase(2);
	view.SyncActiveWorkView(now + MsToTime(300), true);
	Check(!view.m_panelAnimationActive, "animation opt-out snaps immediately");
	settings.AnimateActiveWork = true;
	view.m_panelAnimationsAllowed = false;
	view.m_trace.m_activeProcesses.erase(3);
	view.SyncActiveWorkView(now + MsToTime(400), true);
	Check(!view.m_panelAnimationActive, "reduced motion / unsupported backend snaps immediately");
	view.Reset();
	Check(view.m_panelRows.empty() && view.m_panelOrder.empty() && !view.m_panelAnimationActive && view.m_panelLayoutHeight == -1, "seek/new trace resets animation and layout state");
	VisualizerConfig embeddedConfig(TC(""));
	embeddedConfig.parent = 1;
	Visualizer embedded(embeddedConfig, logger, backend);
	Check(!embedded.IsActiveWorkView() && !embeddedConfig.ActiveWorkView, "embedding honors the caller-selected persisted view");
	embeddedConfig.ActiveWorkView = true;
	Visualizer embeddedActive(embeddedConfig, logger, backend);
	Check(embeddedActive.IsActiveWorkView(), "embedding restores the saved Active Work view");
	bool embeddedLayers[Visualizer::VisualizerFlag_Count];
	memcpy(embeddedLayers, &embedded.m_config.showProgress, sizeof(embeddedLayers));
	embedded.m_clientWidth = 1100; embedded.m_clientHeight = 450;
	embedded.UpdateDefaultFont(); embedded.UpdateProcessFont();
	embedded.SetActiveWorkView(!embedded.IsActiveWorkView());
	Check(!embedded.IsActiveWorkView(), "parented startup default can be toggled off");
	embedded.SetActiveWorkView(!embedded.IsActiveWorkView());
	Check(embedded.IsActiveWorkView() && memcmp(embeddedLayers, &embedded.m_config.showProgress, sizeof(embeddedLayers)) == 0, "parented view toggles back without changing overview layers");
	view.m_trace.m_activeProcesses.clear();
	Check(!view.WantsPanelMotion(), "no continuous presentation timer for empty canvas");
	view.m_traceView.finished = false; Check(view.GetPanelWatermarkText().Equals(TC("In Progress")), "empty active-work gap is not Success");
	view.m_traceView.finished = true; view.m_traceView.progressProcessesTotal = 20; view.m_traceView.progressProcessesDone = 10;
	Check(view.GetPanelWatermarkText().Equals(TC("Incomplete")), "unfinished recording is not Success");
	view.m_traceView.progressProcessesDone = 20; Check(view.GetPanelWatermarkText().Equals(TC("Success")), "successful completion watermark");
	view.m_traceView.progressErrorCount = 1; Check(view.GetPanelWatermarkText().Equals(TC("Error")), "failed completion watermark");
	Visualizer alertView(config, logger, backend);
	alertView.m_clientHeight = 450; alertView.UpdateDefaultFont(); alertView.UpdateProcessFont();
	alertView.m_traceView.sessions.emplace_back(); alertView.m_traceView.progressProcessesTotal = 100;
	alertView.m_traceView.progressProcessesDone = 25; alertView.m_traceView.progressErrorCount = 3;
	alertView.m_replay = 1; alertView.m_paused = true; alertView.SetReplayPosition(MsToTime(1100));
	for (bool panel : {false, true})
	for (int width : {450, 600, 1100})
	{
		alertView.m_config.ActiveWorkView = panel; alertView.m_clientWidth = width;
		alertView.m_traceView.finished = false;
		alertView.m_traceView.lastKillProcessTime = 0; alertView.m_traceView.lastSpawningDelayStartTime = 0;
		int quietHeight = panel ? alertView.GetPanelHeaderHeight() : alertView.GetSummaryHeight();
		for (u32 state : {1u, 2u, 3u, 4u, 5u})
		{
			alertView.m_traceView.lastKillReason = TC("race");
			alertView.m_traceView.lastKillProcessTime = state & Visualizer::Alert_Killing ? MsToTime(1000) : (state & Visualizer::Alert_RecentKill ? MsToTime(100) : 0);
			alertView.m_traceView.lastSpawningDelayStartTime = state & Visualizer::Alert_Throttling ? MsToTime(100) : 0;
			alertView.m_traceView.lastSpawningDelayEndTime = MsToTime(5000);
			Check(alertView.GetSummaryAlertState() == state, "deterministic active/recent/throttle test state");
			Check((panel ? alertView.GetPanelHeaderHeight() : alertView.GetSummaryHeight()) == quietHeight, "alerts never add a row or change the canvas height");
			backend.context.alerts.clear(); backend.context.textDraws.clear();
			if (panel) alertView.PaintActiveWorkView(backend.context); else alertView.PaintSummary(backend.context);
			Check(backend.context.alerts.size() == 1, "scheduler messages share one inline badge");
			auto& alert = backend.context.alerts[0];
			auto controls = alertView.GetSummaryButtonRect(Visualizer::Button_Layers);
			Check(alert.bar.top == 6 && alert.bar.bottom <= controls.bottom && alert.bar.left > 80 && alert.bar.right < controls.left, "alert stays between stats and controls with its text optically centered in the badge");
			if (state & Visualizer::Alert_Throttling) Check(alert.text.find(TC("THROTTLING")) != TString::npos, "throttling stays visible alongside killing");
			if (state & Visualizer::Alert_Killing) Check(alert.text.find(TC("KILLING")) != TString::npos, "killing stays visible alongside throttling");
			if (state & (Visualizer::Alert_Killing | Visualizer::Alert_RecentKill)) Check(alert.brush == alertView.m_summaryNeutralBrush && alert.color == alertView.m_mutedColor, "race killing uses a neutral badge rather than the memory-error red");
			else Check(alert.brush == alertView.m_summaryWarningBrush && alert.color == alertView.m_textWarningColor, "memory throttling remains a warning badge");
			if (width == 1100 && state & (Visualizer::Alert_Killing | Visualizer::Alert_RecentKill)) Check(alert.text.find(TC(": race")) != TString::npos, "kill reason retained when room permits");
			bool errorsVisible = false; for (auto& text : backend.context.textDraws) errorsVisible |= text == TC("3 errors");
			Check(errorsVisible, "nonzero errors retain priority over secondary stats in narrow headers");
		}
		alertView.m_traceView.lastKillReason = TC("mem"); alertView.m_traceView.lastKillProcessTime = MsToTime(1000); alertView.m_traceView.lastSpawningDelayStartTime = 0;
		backend.context.alerts.clear();
		if (panel) alertView.PaintActiveWorkView(backend.context); else alertView.PaintSummary(backend.context);
		Check(backend.context.alerts.size() == 1 && backend.context.alerts[0].brush == alertView.m_summaryErrorBrush && backend.context.alerts[0].color == alertView.m_textErrorColor, "out-of-memory killing alone uses the red error badge");
		alertView.m_traceView.finished = true; backend.context.alerts.clear();
		if (panel) alertView.PaintActiveWorkView(backend.context); else alertView.PaintSummary(backend.context);
		Check(backend.context.alerts.empty(), "completed trace does not display stale scheduling alerts");
	}
	alertView.m_config.ActiveWorkView = true; alertView.m_clientWidth = 1100;
	alertView.m_traceView.statusMap[(10ull << 32) | 6].text = TC("Running. 55 agents");
	backend.context.hordeY = -1; alertView.PaintActiveWorkView(backend.context);
	const int primaryHeight = alertView.m_defaultFont.height + 16;
	Check(backend.context.hordeY == primaryHeight + 1 && alertView.GetPanelHeaderHeight() == primaryHeight + 1 + alertView.m_defaultFont.height + 3, "Active Work leaves exactly one pixel above the Horde row and reserves it in the canvas layout");
	puts("PASS: independent view/layers; 2000 processes; tied starts; sliding; continuous heights; text fade; settled/disabled/reset states");
	puts("PASS: inline killing/throttling/recent alerts in both views; stable height; narrow controls/error priority; completed cleanup");
	return 0;
}
