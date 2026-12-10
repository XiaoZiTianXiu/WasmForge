// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaTraceReader.h"
#include "UbaVisualizerBackend.h"
#include "UbaVisualizerConfig.h"
#include "UbaVisualizerReport.h"

namespace uba
{
	enum class VisualizerMenuKind : u8;
	////////////////////////////////////////////////////////////////////////////////////////////////////

	class Visualizer
	{
	public:
		struct HitTestResult;
		Visualizer(VisualizerConfig& config, Logger& logger, VisualizerBackend& backend);
		void InitBrushes();

		u64 GetPlayTime(u64 now = GetTime());
		void SetReplayPosition(u64 time, u64 now = GetTime());
		void SetReplaySpeed(u32 speed, u64 now = GetTime());
		void SetPlaybackPaused(bool paused, u64 now = GetTime());
		bool Seek(u64 time);
		int GetTimelineHeight();
		int GetTimelineTop();
		StringBufferBase& GetTitlePrefix(StringBufferBase& out);
		StringBuffer<128> GetWorldTime(u64 time);
		StringBuffer<128> GetWorldTime(float seconds);
		bool ActiveProcessesShouldFillHeight() const;
		bool IsCompactView() const;
		bool IsFilterCompactView() const;
		void FilterChanged();
		void ToggleFilterCompactView();
		const Vector<TString>& GetFilterTerms() const;
		bool MatchesFilter(const TraceView::Process& process) const;
		bool MatchesFilter(const TraceView::WorkRecord& work) const;
		u32 GetSessionFilterMatchCount(u32 sessionIndex) const;
		int PaintSessionFilterCount(VisualizerBackend::PaintContext& context, u32 sessionIndex, int top, int right);
		void PaintFilterPanel(VisualizerBackend::PaintContext& context, u32 visibleBoxes);
		bool IsActiveWorkView() const;
		u32 GetVisibleErrorCount() const;
		u32 GetVisibleProgressDone() const;
		bool IsBuildCancelled() const;
		void SetActiveWorkView(bool active);
		int GetPanelHeaderHeight();
		void SyncActiveWorkView(u64 now, bool animate);
		bool AdvancePanelAnimation(u64 now);
		bool WantsPanelMotion() const;
		struct PanelTimeTransform
		{
			double offset = 16, pixelsPerSecond = 1, pixelsPerTick = 1;
			double ToX(u64 time) const { return offset + double(time) * pixelsPerTick; }
		};
		PanelTimeTransform GetPanelTimeTransform(u64 playTime) const;
		virtual void SchedulePanelAnimation(bool animate) {}
		void UpdateLaneGutter();
		bool NeedsCacheStatusHeading() const;
		int GetSummaryHeight();
		int GetSummaryPrimaryHeight() const;
		u32 GetSummaryAlertState();
		RECT GetSummaryButtonRect(u32 button) const;
		void PaintSummaryButtons(VisualizerBackend::PaintContext& context);
		struct TraceTab
		{
			TString key, name, label;
			TString displayLabel;
			int labelWidth = -1, labelFontHeight = 0;
			bool file = false, live = false, finished = false;
			u32 errors = 0;
			u32 incompatibleVersion = 0; // Trace format this reader cannot open; 0 when readable or not yet known.
			std::shared_ptr<TraceReader::RetainedData> retained;
		};
		// Explains live traces that are listed but cannot be opened by this build.
		bool GetIncompatibleTraceText(StringBufferBase& out) const;
		TraceTab* FindTraceTab(StringView key);
		void RegisterCurrentTrace();
		bool RefreshTraceTabs(bool autoSwitch = true);
		bool ActivateTraceTab(StringView key, bool requireLive = false);
		bool ToggleTracePin(StringView key);
		bool HandleTraceControl();
		RECT GetTraceControlsRect() const;
		RECT GetTracePinRect() const;
		void PaintTracePin(VisualizerBackend::PaintContext& context, RECT rect, bool pinned, bool hovered);
		void PaintTraceTabs(VisualizerBackend::PaintContext& context);
		bool HitTestTraceControls(HitTestResult& result, POINT point);
		void ShowHelp();
		void ShowBuildStats();
		void BuildStatsReport(TooltipReport& report, u64 playTime);
		void PaintHelpTooltip(VisualizerBackend::PaintContext& context);
		void BuildHelpTooltip(TooltipReport& report, bool mac);
		// Native backends supply wheel deltas in pixels (120 per mouse-wheel notch).
		bool HandleScroll(POINT point, float dx, float dy, bool control, bool horizontalZoom);
		void EndScrollZoomGesture();
		void SetAutoScaleHorizontal(bool enabled, bool rememberPreference);
		bool SaveConfig();
		void OpenMenu(VisualizerMenuKind kind, POINT point);
		void OpenContextMenu(POINT point);
		void CloseContextMenu(bool clearSelection = false);
		bool UpdateContextMenuHover(POINT point);
		bool HandleContextMenuClick(POINT point);
		void PaintContextMenu(VisualizerBackend::PaintContext& context);
		void ExecuteContextMenuCommand(u32 command);
		void PanView(float dx, float dy);
		RECT GetSessionInfoRect(int top) const;
		RECT GetSessionLinkRect(u32 index, int top) const;
		StringView GetSessionLink(u32 index) const;

		using Font = VisualizerBackend::Font;
		using PaintContext = VisualizerBackend::PaintContext;
		void PaintActiveWorkView(PaintContext& context);
		StringView GetPanelWatermarkText() const;
		void PaintPanelWatermark(PaintContext& context, const RECT& canvas);
		void PaintPanelTimeline(PaintContext& context, const PanelTimeTransform& transform, u64 playTime);
		void HitTestActiveWorkView(HitTestResult& result, const POINT& point);
		void PaintSummary(PaintContext& context);
		int PaintSummaryAlert(PaintContext& context, int infoLeft, int preferredInfoWidth, int right, int top, int bottom, int minimumInfoWidth = 0);
		void BuildProcessTooltip(TooltipReport& report, const TraceView::Process& process);
		void PaintProcessTooltip(PaintContext& context, u64 playTime);
		void PaintGraphTooltip(PaintContext& context);
		void PaintWorkTooltip(PaintContext& context, u64 playTime);
		void PaintActiveGraphTooltip(PaintContext& context);
		void BuildSessionTooltip(TooltipReport& report, u32 sessionIndex);
		void PaintSessionTooltip(PaintContext& context);
		void PaintErrorTooltip(PaintContext& context);
		void BuildErrorTooltip(TooltipReport& report, bool incremental = false);
		bool AutoShowFirstError();
		const SourceLocation* GetTooltipSourceLink(POINT point) const;
		bool HandlePinnedTooltipClick(POINT point);
		bool HandleTooltipDetailsClick(POINT point);
		bool BeginTooltipSelection(POINT point, bool extend = false);
		bool UpdateTooltipInteraction(POINT point);
		bool EndTooltipSelection(POINT point);
		void ClearTooltipInteraction();
		void UpdateTooltipCopyText(TooltipReport& report, bool remapDuration);
		bool IsTooltipSelectionHeld(const TooltipReport& report) const;
		bool SelectAllTooltipText();
		TString GetTooltipCopyText(bool all = false) const;
		u32 HitTooltipText(POINT point);
		int GetTooltipCaretWidth(PaintContext& context, StringView text, u32 offset, u32 length);
		virtual bool OpenSourceFile(const SourceLocation& source) { return false; }
		virtual void CopyTextToClipboard(const TString&) {}
		virtual void MarkSettingsDirty() {}
		virtual void ExecutePlatformMenuCommand(u32) {}
		virtual bool OpenHyperLink(const TString& url) { return false; }
		bool OpenSelectedHyperLink();
		bool IsClickableHovered() const;
		void HitTestStatusLinks(HitTestResult& outResult, const POINT& pos) const;
		bool BeginStatusLink(PaintContext& context, const RECT& rect, const TString& link);
		void PaintTooltipReport(PaintContext& context, TooltipReport& report);
		bool LayoutErrorReport(PaintContext& context, TooltipReport& report);
		void PaintSessionHeader(PaintContext& context, TraceView::Session& session, u32 index, int top);
		void PaintSessionInfoButton(PaintContext& context, u32 index, int top);
		void PaintSessionLinkButton(PaintContext& context, u32 index, int top);
		bool IsSessionCollapsed(u32 index);
		void SyncSessionDisplay();
		void SetCollapseNewHelpers(bool collapsed);
		void ToggleSession(u32 index);
		void SetAllSessionsCollapsed(bool collapsed);
		void RecalculateLayout();
		int GetGraphHeight() const { return int(Max(24u, Min(m_config.graphHeight, 192u))); }
		void SetGraphHeight(int height);
		static constexpr u32 GraphHeightPresets[] = {24, 48, 80, 128};

		void HitTest(HitTestResult& outResult, PaintContext& context, const POINT& pos);
		void PaintAll(PaintContext& context, const RECT& clientRect);
		void PaintProcessRect(PaintContext& context, TraceView::Process& process, RECT rect, const RECT& progressRect, bool selected, bool writingBitmap);
		void PaintActiveProcesses(PaintContext& context, int& posY, const Function<void(TraceView::ProcessLocation&, u32, bool)>& drawProcess);
		void PaintTimeline(PaintContext& context);
		using DrawTextFunc = Function<void(const StringBufferBase& text, RECT& rect, u32* outWidth)>;
		void PaintDetailedStats(PaintContext& context, int& posY, const RECT& progressRect, TraceView::Session& session, bool isRemote, u64 playTime, const DrawTextFunc& drawTextFunc);
		void PrintCacheWriteStats(Logger& logger, u32 processId);
		void WriteProcessStats(Logger& out, const TraceView::Process& process);
		void WriteWorkStats(Logger& out, const TraceView::WorkRecord& record);

		// Build clipboard text for the current selection. Platform code only handles the actual clipboard write.
		TString GetSelectedSessionInfo();
		TString GetSelectedProcessInfo();
		TString GetSelectedProcessLog();
		TString GetSelectedProcessBreadcrumbs();
		TString GetSelectedWorkInfo();

		virtual void PaintEmptyScreen(PaintContext& context);
		virtual void FinishIncompatible();
		virtual void Redraw(bool now);
		virtual void UpdateScrollbars(bool redraw);
		virtual void PostNewTitle(const StringView& title);
		virtual bool UpdateSelection();
		virtual void StopUpdate();
		virtual bool HasFocus() const { return true; }
		virtual void GetFontMetrics(int& outFh, int& outOffset, int height);

		bool NewTrace(u32 replay, bool paused);
		bool UpdateTrace();
		bool UpdateAutoscroll();
		void Reset();
		bool Unselect();
		void UpdateFont(Font& font, int height, bool createUnderline, bool processLabel = false);
		void UpdateDefaultFont();
		void UpdateContextMenuFont();
		void UpdateTooltipFonts();
		void UpdateProcessFont();
		void DirtyBitmaps(bool full);
		bool UpdateSelection(POINT pos);
		void UnselectAndRedraw();

		enum VisualizerFlag
		{
			#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) VisualizerFlag_##name,
			UBA_VISUALIZER_FLAGS1
			#undef UBA_VISUALIZER_FLAG
			VisualizerFlag_Count
		};
		static constexpr u32 Button_Options = VisualizerFlag_Count;
		static constexpr u32 Button_Layers = VisualizerFlag_Count + 1;
		static constexpr u32 Button_Help = VisualizerFlag_Count + 2;
		static constexpr u32 Button_TracePin = VisualizerFlag_Count + 3;
		static constexpr u32 Button_TraceMore = VisualizerFlag_Count + 4;
		static constexpr u32 Button_FilterCompact = VisualizerFlag_Count + 5;
		enum SummaryAlert { Alert_Throttling = 1, Alert_Killing = 2, Alert_RecentKill = 4 };

		struct Stats
		{
			u64 sampleTime = 0;
			u64 sessionIndex = ~u64(0); // Keep the memcmp prefix free of alignment padding.
			u64 recvBytesPerSecond = 0;
			u64 sendBytesPerSecond = 0;
			u64 ping = 0;
			u64 memAvail = 0;
			u64 memTotal = 0;
			u64 memPhysicalAvail = 0;
			u64 memPhysicalTotal = 0;
			u64 memPageFileInUse = 0;
			u64 memPageFileTotal = 0;
			u64 recvBytes = 0;
			u64 sendBytes = 0;
			u64 procActive = 0;
			float cpuLoad = 0;
			u16 connectionCount = 0;

			struct Drive
			{
				u8 busyPercent;
				u32 readPerSecond = 0;
				u32 writePerSecond = 0;
			};
			Map<char, Drive> drives;
			bool operator==(const Stats& o) const;
		};

		struct HitTestResult
		{
			u32 section = ~0u;
			TraceView::ProcessLocation processLocation;
			bool processSelected = false;
			bool errorsSelected = false;
			u32 sessionSelectedIndex = ~0u;
			bool sessionCollapseSelected = false;
			bool sessionInfoSelected = false;
			bool statsSelected = false;
			Stats stats;
			u32 buttonSelected = ~0u;
			u32 traceButtonSelected = ~0u;
			bool tracePinSelected = false;
			float timelineSelected = 0;
			u32 fetchedFilesSelected = ~0u;
			bool workSelected = false;
			u32 workTrack = ~0u;
			u32 workIndex = ~0u;
			bool activeProcessGraphSelected = false;
			u16 activeProcessCount = 0u;
			TString hyperLink;
		};

		struct ProcessBrushes
		{
			BrushHandle inProgress = 0;
			BrushHandle inProgressRace = 0;
			BrushHandle success = 0;
			BrushHandle error = 0;
			BrushHandle returned = 0;
			BrushHandle recv = 0;
			BrushHandle send = 0;
			BrushHandle cacheFetchTest = 0;
			BrushHandle cacheFetchDownload = 0;
			BrushHandle cacheMiss = 0;
			BrushHandle warning = 0;
			BrushHandle idle = 0;
		};

		Logger& m_logger;
		VisualizerConfig m_config;
		// Manual zoom suspends auto-fit for the current view without changing what
		// the user explicitly chose for the next launch.
		bool m_autoScaleHorizontalPreference = true;
		bool m_autoScaleHorizontalPreferenceDirty = false;
		TraceReader m_trace;
		TraceView m_traceView;
		u32 m_lastSummaryAlertState = 0;
		VisualizerBackend& m_backend;

		StringBuffer<256> m_namedTrace;
		StringBuffer<256> m_fileName;
		NetworkClient* m_client = nullptr;
		Event m_clientDisconnect;
		Event m_listenTimeout;
		StringBuffer<256>m_listenChannel;
		StringBuffer<256> m_newTraceName;
		bool m_usingNamed = false;

		Futex m_activeTracesLock;
		Vector<TString> m_activeTraces; // Live traces on the listen channel, newest first

		struct TraceButton { RECT rect; u32 tabIndex; RECT pinRect = {}; };
		Vector<TraceTab> m_traceTabs; // UI thread only; listener only updates m_activeTraces.
		Vector<TString> m_dismissedTraceKeys; // Completed unpins awaiting removal from the channel snapshot.
		TString m_currentTraceKey;
		TString m_pendingAutoTraceKey;
		Vector<TString> m_traceMenuKeys; // Snapshot for an open native trace chooser.
		std::shared_ptr<TraceReader::RetainedData> m_pendingTraceData;
		u32 m_firstTraceTab = 0, m_visibleTraceTabs = 0;
		RECT m_traceMoreRect = {};
		bool m_tracePinSelected = false;
		struct StatusLink { RECT rect; TString link; };
		Vector<StatusLink> m_statusLinks;
		Vector<TraceButton> m_traceButtons; // Rebuilt each paint; hwnd thread only
		u32 m_traceButtonSelected = ~0u;


		int m_clientWidth;
		int m_clientHeight;

		ProcessBrushes m_processBrushes[2]; // Non-selected and selected

		struct SessionDisplay
		{
			struct Graph
			{
				Vector<POINT> points;
				size_t count = ~size_t(0);
				u64 lastTime = 0;
				double lastValue = 0, maxValue = 0, valueScale = 0;
				float timeScale = 0;
				int x = 0, y = 0, width = 0, height = 0;
			};
			UnorderedMap<u32, Graph> graphs;
			// -1 follows the disconnect option; 0/1 is the user's explicit override.
			int collapseOverride = -1;
		};
		Vector<SessionDisplay> m_sessionDisplay;
		bool m_sessionCollapseSelected = false;
		bool m_sessionInfoSelected = false;
		bool m_sessionHeaderHasErrors = false;
		bool m_sessionHeaderHasProxy = false;
		BrushHandle m_headerBrush = nullptr;
		BrushHandle m_sessionConnectedBrush[2] = {};
		BrushHandle m_summaryHealthyBrush = nullptr;
		BrushHandle m_summaryNeutralBrush = nullptr;
		BrushHandle m_summaryWarningBrush = nullptr;
		BrushHandle m_summaryErrorBrush = nullptr;
		PenHandle m_cursorPen = nullptr;
		PenHandle m_tracePinIdlePen = nullptr;
		BrushHandle m_tracePinBrush = nullptr;
		COLORREF m_mutedColor = {};

		COLORREF m_textColor = {};
		COLORREF m_processTextColor = {};
		COLORREF m_textWarningColor = {};
		COLORREF m_textErrorColor = {};
		COLORREF m_sendColor = {};
		COLORREF m_recvColor = {};
		COLORREF m_cpuColor = {};
		COLORREF m_memColor = {};
		COLORREF m_memPhysicalColor = {};
		COLORREF m_memPageFileColor = {};
		COLORREF m_driveColor = {};
		COLORREF m_activeProcColor = {};
		BrushHandle m_backgroundBrush = 0;
		COLORREF m_canvasColor = RGB(28, 33, 40);
		BrushHandle m_tooltipBackgroundBrush = 0;
		BrushHandle m_errorGroupBrush = nullptr;
		BrushHandle m_traceButtonBrush = 0;
		BrushHandle m_traceButtonSelectedBrush = 0;
		PenHandle m_textPen = 0;
		PenHandle m_separatorPen = 0;
		PenHandle m_sendPen = 0;
		PenHandle m_recvPen = 0;
		PenHandle m_cpuPen = 0;
		PenHandle m_memPen = 0;
		PenHandle m_memPhysicalPen = 0;
		PenHandle m_memPageFilePen = 0;
		PenHandle m_drivePen = 0;
		PenHandle m_activeProcPen = 0;
		PenHandle m_processUpdatePen = 0;
		PenHandle m_checkboxPen = 0;
		int m_sessionStepY = 0;

		int m_processFontOffsetY = 0;

		Font m_defaultFont;
		int m_viewButtonWidth = 36;
		int m_traceEllipsisWidth = 0;
		bool m_menuOpen = false;
		struct ContextMenuRow
		{
			TString text;
			u32 command = 0;
			bool checked = false, enabled = true, separator = false, heading = false;
			u8 column = 0;
			RECT rect = {};
		};
		enum class ContextMenuZoomKind : u8 { Canvas, Detail, Horizontal, Menu };
		struct ContextMenuZoomRow { TString text, value; u32 target = 0; ContextMenuZoomKind kind = ContextMenuZoomKind::Canvas; RECT rect = {}, valueRect = {}, minusRect = {}, plusRect = {}; };
		TString GetZoomDisplayValue(ContextMenuZoomKind kind, u32 target);
		void ShowZoomFeedback(ContextMenuZoomKind kind, u32 target);
		void PaintZoomFeedback(PaintContext& context, u64 now);
		bool AdvanceZoomFeedback(u64 now);
		bool WantsZoomFeedback() const { return !m_zoomFeedbackText.empty(); }
		Vector<ContextMenuRow> m_contextMenuRows;
		Vector<ContextMenuZoomRow> m_contextMenuZoomRows;
		bool m_contextMenuOpen = false;
		int m_contextMenuHover = -1;
		RECT m_contextMenuBounds = {};
		POINT m_contextMenuAnchor = {}, m_contextMenuZoomPoint = {};
		SourceLocation m_contextMenuSource;
		Font m_summaryFont;
		Font m_processFont;
		Font m_laneFont;
		u32 m_laneGutterDigits = 0;
		int m_laneGutterWidth = 18;
		Font m_timelineFont;
		Font m_popupFont;
		Font m_tooltipFont, m_tooltipTitleFont;
		Font m_contextMenuFont;
		TooltipReport m_processReport;
		TooltipReport m_sessionReport;
		TooltipReport m_errorReport;
		bool m_tooltipLayoutPending = false;
		TooltipReport m_graphReport, m_workReport, m_activeGraphReport;
		TooltipReport m_helpReport;
		bool m_helpVisible = false;
		TooltipReport m_buildStatsReport;
		bool m_buildStatsVisible = false;
		float m_zoomScrollRemainder = 0, m_tooltipScrollRemainder = 0, m_tooltipZoomRemainder = 0;
		u32 m_zoomScrollTarget = ~0u;
		Stats m_graphReportStats;
		u64 m_workReportRevision = 0, m_workReportStop = 0, m_activeGraphReportCount = ~u64(0);
		u32 m_workReportTrack = ~0u, m_workReportIndex = ~0u;
		u32 m_errorReportCount = ~0u;
		size_t m_errorReportFailures = ~size_t(0);
		RECT m_errorCountRect = {}, m_tooltipBounds = {};
		RECT m_tooltipDetailsRect = {};
		RECT m_tooltipScrollbarTrack = {}, m_tooltipScrollbarThumb = {};
		int m_tooltipScrollMax = 0, m_tooltipScrollPage = 0, m_tooltipScrollbarDragOffset = 0;
		bool m_tooltipScrollbarHovered = false, m_tooltipScrollbarPressed = false, m_tooltipScrollbarDragging = false;
		bool m_errorsSelected = false;
		bool m_firstErrorObserved = false; // Once per source load/replay, not per seek or dismissal.
		struct TooltipSourceLink { RECT rect; const SourceLocation* source; };
		Vector<TooltipSourceLink> m_tooltipSourceLinks;
		TString m_tooltipActionStatus;
		struct TooltipTextRun { StringView text; RECT rect; u32 offset; bool heading; };
		Vector<TooltipTextRun> m_tooltipTextRuns;
		UnorderedMap<u64, int> m_tooltipCaretWidths; // Lazy prefix measurements, cleared on reflow.
		TooltipReport* m_tooltipTextReport = nullptr;
		TooltipReport* m_tooltipInteractionReport = nullptr;
		const SourceLocation* m_tooltipHoveredSource = nullptr;
		SourceLocation m_tooltipPressedSource;
		u32 m_tooltipSelectionStart = 0, m_tooltipSelectionEnd = 0;
		bool m_tooltipSelecting = false, m_tooltipSelectionMoved = false;
		POINT m_tooltipPressPoint = {};
		u32 m_sessionReportIndex = ~0u;
		u64 m_sessionReportRevision = 0, m_sessionReportDisconnect = 0;
		size_t m_sessionReportCacheCount = 0, m_sessionReportInfoCount = 0, m_sessionReportUpdateCount = 0;
		bool m_sessionReportFinished = false;
		TraceView::ProcessLocation m_reportLocation;
		u64 m_reportStop = 0, m_reportCacheVersion = 0;
		size_t m_reportStatsSize = 0, m_reportLogSize = 0, m_reportBreadcrumbSize = 0;
		Font m_panelFont, m_panelSmallFont;
		Font m_panelWatermarkFont;
		int m_watermarkCanvasWidth = -1, m_watermarkCanvasHeight = -1, m_watermarkTextWidth = 0;
		TString m_watermarkText;
		struct PanelRow
		{
			TraceView::ProcessLocation location;
			u64 start = 0, transitionStart = 0;
			u32 id = 0;
			TString label;
			float y = 0, height = 0, opacity = 0;
			float fromY = 0, fromHeight = 0, fromOpacity = 0;
			float targetY = 0, targetHeight = 0, targetOpacity = 0;
			u64 labelTransitionStart = 0;
			float labelOpacity = 0, fromLabelOpacity = 0, targetLabelOpacity = 0;
			bool seen = false;
		};
		Map<u32, PanelRow> m_panelRows;
		Vector<PanelRow*> m_panelOrder;
		bool m_panelAnimationActive = false;
		bool m_panelAnimationsAllowed = false; // Native backend enables this only when it can schedule GPU animation.
		int m_panelLayoutHeight = -1, m_panelLayoutWidth = -1;
		int m_panelLayoutHeader = -1;
		u32 m_panelLayoutMaxHeight = 0;
		float m_overviewScrollX = 0, m_overviewScrollY = 0, m_overviewScale = 0.5f;

		Font m_activeProcessFont[32];
		u32 m_activeProcessCountHistory[5];
		u32 m_activeProcessCountHistoryIterator = 0;

		bool m_autoScroll = true;
		bool m_paused = false;
		u32 m_replay = 0;
		u64 m_startTime = 0;
		u64 m_replayPosition = 0;
		u64 m_replayWallTime = 0;
		Atomic<bool> m_holdTraceForReplay = false; // Listener thread must not replace manual playback.

		bool m_mouseOverWindow = false;

		int m_progressRectLeft = 30;
		int m_contentWidth = 0;
		int m_contentHeight = 0;

		float m_scrollPosX = 0;
		float m_scrollPosY = 0;
		float m_zoomValue = 0.5f;
		float m_horizontalScaleValue = 0.5f;

		u32 m_activeSection = ~0u;
		TraceView::ProcessLocation m_processSelectedLocation;
		bool m_processSelected = false;
		u32 m_sessionSelectedIndex = ~0u;
		bool m_statsSelected = false;
		bool m_activeProcessGraphSelected = false;
		u64 m_activeProcessCount = 0u;
		Stats m_stats;
		u32 m_buttonSelected = ~0u;
		float m_timelineSelected = 0;
		u32 m_fetchedFilesSelected = ~0u;
		TString m_hyperLinkSelected;

		TString m_filterString;
		mutable TString m_filterTermsString;
		mutable Vector<TString> m_filterTerms;
		RECT m_filterCompactRect = {};
		RECT m_filterPanelRect = {};
		bool m_selectionPinned = false;
		int m_tooltipScroll = 0;
		POINT m_tooltipAnchor = {};

		UnorderedMap<Color, BrushHandle> m_coloredBrushes;

		bool m_workSelected = false;
		u32 m_workTrack = ~0u;
		u32 m_workIndex = ~0u;
		BrushHandle m_sessionStatusBrush[2] = {}; // Appended to preserve offsets used by regression-linked objects.
		TString m_zoomFeedbackText;
		u64 m_zoomFeedbackUntil = 0;
		float m_horizontalScaleRemainder = 0; // Appended to preserve offsets used by regression-linked objects.

		struct DrawTextLogger;
		void DrawCenteredText(VisualizerBackend::PaintContext& context, const StringBuffer<>* rows, u32 rowCount, BrushHandle backgroundBrush);
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
