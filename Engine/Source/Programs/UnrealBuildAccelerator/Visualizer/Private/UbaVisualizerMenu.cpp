// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizerMenu.h"

namespace uba
{
	using Menu = Vector<VisualizerMenuItem>;
	enum { LayerBase = Popup_LayerFirst - 1,
		#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) Layer_##name,
		UBA_VISUALIZER_FLAGS1
		#undef UBA_VISUALIZER_FLAG
	};
	static void Add(Menu& menu, const tchar* text, u32 command, bool checked = false, bool enabled = true, bool radio = false)
	{
		menu.push_back({text, command, checked, enabled, radio, {}});
	}
	static Menu& Group(Menu& menu, const tchar* text, bool enabled = true)
	{
		menu.push_back({text, 0, false, enabled, false, {}}); return menu.back().children;
	}
	static void Gap(Menu& menu) { menu.emplace_back(); }
	static void HelperActions(Menu& menu, const VisualizerConfig& c)
	{
		Add(menu, TC("Expand all helpers"), Popup_ExpandAll, false, c.showTitleBars);
		Add(menu, TC("Collapse all helpers"), Popup_CollapseAll, false, c.showTitleBars);
		Add(menu, TC("Auto-collapse disconnected helpers"), Popup_AutoCollapseDisconnected, c.AutoCollapseDisconnected);
		Add(menu, TC("New helpers start collapsed"), Popup_CollapseNewHelpers, c.CollapseNewHelpers);
	}

	Vector<VisualizerMenuItem> BuildVisualizerMenu(Visualizer& v, VisualizerMenuKind kind)
	{
		Menu menu;
		auto& c = v.m_config;
		if (kind == VisualizerMenuKind::Traces)
		{
			v.m_traceMenuKeys.clear();
			for (auto& tab : v.m_traceTabs)
			{
				StringBuffer<> label; label.Append(tab.label);
				if (tab.retained) label.Append(TCV("  [Pinned]"));
				if (tab.finished) label.Append(TCV("  [Finished]"));
				Add(menu, label.data, Popup_TraceFirst + u32(v.m_traceMenuKeys.size()), tab.key == v.m_currentTraceKey, true, true);
				v.m_traceMenuKeys.push_back(tab.key);
			}
			return menu;
		}
		if (kind == VisualizerMenuKind::View)
		{
			Add(menu, TC("Overview"), Popup_Overview, !v.IsActiveWorkView(), true, true);
			Add(menu, TC("Active Work\tCtrl+Tab"), Popup_MinimalPanel, v.IsActiveWorkView(), true, true);
			Gap(menu);
			if (v.IsActiveWorkView())
			{
				Add(menu, TC("Animate process transitions"), Popup_AnimatePanel, c.AnimateActiveWork);
				Add(menu, TC("Fit timeline automatically"), Popup_AutoScaleHorizontal, c.AutoScaleHorizontal);
				return menu; // Overview-only checkboxes cannot change this distinct view.
			}
			Add(menu, TC("Process labels"), Popup_ShowProcessText, c.ShowProcessText);
			Add(menu, TC("Detailed session counters"), Layer_DetailedData, c.showDetailedData);
			Add(menu, TC("Finished processes"), Layer_FinishedProcesses, c.showFinishedProcesses);
			Add(menu, TC("Read/write shading"), Popup_ShowReadWriteColors, c.ShowReadWriteColors);
			Add(menu, TC("CPU and memory graphs"), Layer_CpuMemStats, c.showCpuMemStats);
			Add(menu, TC("Network graphs"), Layer_NetworkStats, c.showNetworkStats);
			Add(menu, TC("Disk graphs"), Layer_DriveStats, c.showDriveStats);
			Gap(menu);
			HelperActions(menu, c);
			Gap(menu);
			Add(menu, TC("Fit timeline automatically"), Popup_AutoScaleHorizontal, c.AutoScaleHorizontal);
			// Keep the everyday actions direct. Only infrequent display switches
			// share one submenu, so the main menu still fits ordinary screens.
			auto& details = Group(menu, TC("Advanced display"));
			Add(details, TC("Process bars"), Layer_ProcessBars, c.showProcessBars);
			Add(details, TC("Session headers"), Layer_TitleBars, c.showTitleBars);
			Add(details, TC("Compact session layout"), Popup_CompactView, c.CompactView);
			Add(details, TC("Active helpers first"), Popup_SortActiveRemoteSessions, c.SortActiveRemoteSessions);
			Gap(details);
			Add(details, TC("Timeline ruler"), Layer_Timeline, c.showTimeline);
			Add(details, TC("Keep ruler at bottom"), Popup_LockTimelineToBottom, c.LockTimelineToBottom);
			Add(details, TC("Vertical cursor line"), Layer_CursorLine, c.showCursorLine);
			Gap(details);
			Add(details, TC("Progress indicator"), Layer_Progress, c.showProgress);
			Add(details, TC("Build status messages"), Layer_Status, c.showStatus);
			Gap(details);
			Add(details, TC("Active-process list"), Layer_ActiveProcesses, c.showActiveProcesses);
			Add(details, TC("Active-process count graph"), Layer_ActiveProcessGraph, c.showActiveProcessGraph);
			Add(details, TC("Host worker threads"), Layer_Workers, c.showWorkers);
			return menu;
		}
		if (kind == VisualizerMenuKind::Options)
		{
			bool canPlay = !v.m_traceView.sessions.empty() && !v.m_client;
			Add(menu, TC("Replay from start"), Popup_Replay, false, canPlay);
			Add(menu, v.m_paused ? TC("Resume\tSpace") : TC("Pause\tSpace"), v.m_paused ? Popup_Play : Popup_Pause, false, canPlay && !v.m_traceView.finished);
			Add(menu, v.m_fileName.IsEmpty() ? TC("Return to live") : TC("Jump to end"), Popup_JumpToEnd, false, canPlay && (v.m_replay || v.m_paused));
			Gap(menu);
			auto* tab = v.FindTraceTab(v.m_currentTraceKey);
			Add(menu, TC("Keep this trace pinned"), Popup_PinTrace, tab && tab->retained, tab != nullptr);
			Add(menu, TC("Save trace..."), Popup_SaveAs, false, v.m_trace.m_memoryBegin != nullptr);
			Add(menu, TC("Build statistics..."), Popup_BuildStats, false, !v.m_traceView.sessions.empty());
			Gap(menu);
			Add(menu, TC("Dark theme"), Popup_DarkMode, c.DarkMode);
			Add(menu, TC("Larger interface text"), Popup_IncreaseFontSize);
			Add(menu, TC("Smaller interface text"), Popup_DecreaseFontSize, false, c.fontSize > 10);
			Gap(menu);
			Add(menu, TC("Wheel zooms horizontally"), Popup_ScaleHorizontalWithScrollWheel, c.ScaleHorizontalWithScrollWheel);
			Add(menu, TC("Pop up the first error"), Popup_AutoShowFirstError, c.AutoShowFirstError);
			Add(menu, TC("Show all traces on the channel"), Popup_ShowAllTraces, c.ShowAllTraces);
			Add(menu, TC("Remember window and settings"), Popup_AutoSaveSettings, c.AutoSaveSettings);
			Gap(menu);
			Add(menu, TC("Save settings now"), Popup_SaveSettings);
			Add(menu, TC("Open settings file..."), Popup_OpenSettings);
			Gap(menu); Add(menu, TC("Quit"), Popup_Quit);
			return menu;
		}
		if (v.m_errorsSelected || v.m_processSelected || v.m_sessionSelectedIndex != ~0u || v.m_workSelected || v.m_statsSelected || v.m_activeProcessGraphSelected)
			Add(menu, TC("Pin details"), Popup_PinDetails);
		if (v.m_sessionSelectedIndex != ~0u)
		{
			Add(menu, v.IsSessionCollapsed(v.m_sessionSelectedIndex) ? TC("Expand session") : TC("Collapse session"), Popup_ToggleSession);
			Add(menu, TC("Copy session info"), Popup_CopySessionInfo);
			if (!v.IsActiveWorkView()) { Gap(menu); HelperActions(menu, c); }
		}
		else if (v.m_processSelected)
		{
			auto& process = v.m_traceView.GetProcess(v.m_processSelectedLocation);
			Add(menu, TC("Copy process info"), Popup_CopyProcessInfo);
			if (!process.logLines.empty()) Add(menu, TC("Copy process log"), Popup_CopyProcessLog);
			if (!process.breadcrumbs.empty()) Add(menu, TC("Copy process breadcrumbs"), Popup_CopyProcessBreadcrumbs);
			if (!v.IsActiveWorkView())
			{
				Gap(menu);
				Add(menu, TC("Process labels"), Popup_ShowProcessText, c.ShowProcessText);
				Add(menu, TC("Finished processes"), Layer_FinishedProcesses, c.showFinishedProcesses);
				Add(menu, TC("Read/write shading"), Popup_ShowReadWriteColors, c.ShowReadWriteColors);
			}
		}
		else if (v.m_workSelected) Add(menu, TC("Copy work info"), Popup_CopyWorkInfo);
		else if (v.m_statsSelected)
		{
			Add(menu, TC("CPU and memory graphs"), Layer_CpuMemStats, c.showCpuMemStats);
			Add(menu, TC("Network graphs"), Layer_NetworkStats, c.showNetworkStats);
			Add(menu, TC("Disk graphs"), Layer_DriveStats, c.showDriveStats);
		}
		if (menu.empty()) return BuildVisualizerMenu(v, VisualizerMenuKind::View);
		return menu;
	}

	void Visualizer::OpenContextMenu(POINT point)
	{
		OpenMenu(VisualizerMenuKind::Context, point);
	}

	void Visualizer::OpenMenu(VisualizerMenuKind kind, POINT point)
	{
		m_contextMenuRows.clear();
		m_contextMenuZoomRows.clear();
		m_contextMenuSource = {};
		m_contextMenuAnchor = m_contextMenuZoomPoint = point;
		m_contextMenuHover = -1;

		auto add = [&](StringView text, u32 command, bool checked = false, bool enabled = true, u8 column = 0, bool heading = false)
		{
			m_contextMenuRows.push_back({TString(text.data, text.count), command, checked, enabled, false, heading, column, {}});
		};
		auto gap = [&](u8 column = 0) { m_contextMenuRows.push_back({{}, 0, false, false, true, false, column, {}}); };
		auto zoom = [&](StringView text, u32 target, ContextMenuZoomKind zoomKind = ContextMenuZoomKind::Canvas) { m_contextMenuZoomRows.push_back({TString(text.data, text.count), {}, target, zoomKind, {}, {}, {}, {}}); };
		bool tooltip = kind == VisualizerMenuKind::Context && m_selectionPinned && m_tooltipTextReport && point.x >= m_tooltipBounds.left && point.x < m_tooltipBounds.right && point.y >= m_tooltipBounds.top && point.y < m_tooltipBounds.bottom;
		if (tooltip)
		{
			if (auto* source = GetTooltipSourceLink(point)) m_contextMenuSource = *source;
			if (!m_contextMenuSource.path.empty())
			{
				add(TCV("Open path"), Popup_TooltipOpen);
				add(TCV("Copy path"), Popup_TooltipCopyPath);
				gap();
			}
			add(TCV("Copy selected text"), Popup_TooltipCopySelection, false, !GetTooltipCopyText().empty());
			add(m_buildStatsVisible ? TCV("Copy all statistics") : m_tooltipTextReport == &m_errorReport ? TCV("Copy all errors") : TCV("Copy all details"), Popup_TooltipCopyAll);
			add(TCV("Select all"), Popup_TooltipSelectAll);
			if (m_buildStatsVisible) add(TCV("Refresh statistics snapshot"), Popup_BuildStats);
			zoom(TCV("Detail text size"), 0, ContextMenuZoomKind::Detail);
			zoom(TCV("This menu"), 0, ContextMenuZoomKind::Menu);
		}
		else
		{
			for (auto& item : BuildVisualizerMenu(*this, kind))
			{
				if (!item.children.empty())
				{
					add(ToView(item.text), 0, false, false, 1, true);
					for (auto& child : item.children)
					{
						if (child.text.empty()) gap(1);
						else add(ToView(child.text), child.command, child.checked, child.enabled, 1);
					}
				}
				else if (item.text.empty()) gap();
				else add(ToView(item.text), item.command, item.checked, item.enabled);
			}
			if (kind != VisualizerMenuKind::Options && kind != VisualizerMenuKind::Traces)
			{
				zoom(TCV("Interface text size"), 0);
				zoom(TCV("Process horizontal scale"), 0, ContextMenuZoomKind::Horizontal);
				zoom(TCV("Process zoom"), IsActiveWorkView() ? 1 : 2);
				if (!IsActiveWorkView()) zoom(TCV("Graph height"), 4);
			}
			if (kind != VisualizerMenuKind::Traces) zoom(TCV("This menu"), 0, ContextMenuZoomKind::Menu);
		}
		m_contextMenuOpen = true;
		Redraw(false);
	}

	void Visualizer::CloseContextMenu(bool clearSelection)
	{
		if (!m_contextMenuOpen) return;
		m_contextMenuOpen = false;
		m_contextMenuRows.clear();
		m_contextMenuZoomRows.clear();
		m_contextMenuBounds = {};
		m_contextMenuHover = -1;
		if (clearSelection && !m_selectionPinned) Unselect();
		Redraw(false);
	}

	bool Visualizer::UpdateContextMenuHover(POINT point)
	{
		if (!m_contextMenuOpen) return false;
		int hover = -1;
		auto contains = [&](const RECT& r) { return point.x >= r.left && point.x < r.right && point.y >= r.top && point.y < r.bottom; };
		for (u32 i = 0; i < m_contextMenuZoomRows.size(); ++i)
		{
			if (contains(m_contextMenuZoomRows[i].minusRect)) { hover = -2 - int(i) * 2; break; }
			if (contains(m_contextMenuZoomRows[i].plusRect)) { hover = -3 - int(i) * 2; break; }
		}
		if (hover == -1) for (u32 i = 0; i < m_contextMenuRows.size(); ++i)
			if (!m_contextMenuRows[i].separator && m_contextMenuRows[i].enabled && contains(m_contextMenuRows[i].rect)) { hover = int(i); break; }
		if (hover == m_contextMenuHover) return false;
		m_contextMenuHover = hover;
		return true;
	}

	bool Visualizer::HandleContextMenuClick(POINT point)
	{
		if (!m_contextMenuOpen) return false;
		auto contains = [&](const RECT& r) { return point.x >= r.left && point.x < r.right && point.y >= r.top && point.y < r.bottom; };
		for (auto& zoom : m_contextMenuZoomRows)
		{
			bool minus = contains(zoom.minusRect), plus = contains(zoom.plusRect);
			if (!minus && !plus) continue;
			float delta = plus ? 120.0f : -120.0f;
			bool changed = false;
			if (zoom.kind == ContextMenuZoomKind::Menu)
			{
				u32 size = u32(Max(9, Min(20, int(m_config.menuFontSize) + (plus ? 1 : -1))));
				changed = size != m_config.menuFontSize;
				if (changed) { m_config.menuFontSize = size; UpdateContextMenuFont(); ShowZoomFeedback(ContextMenuZoomKind::Menu, 0); }
			}
			else if (zoom.kind == ContextMenuZoomKind::Horizontal)
				changed = HandleScroll(m_contextMenuZoomPoint, 0, delta, false, true);
			else
			{
				if (zoom.kind == ContextMenuZoomKind::Canvas) { m_zoomScrollTarget = zoom.target; m_zoomScrollRemainder = 0; }
				changed = HandleScroll(m_contextMenuZoomPoint, 0, delta, true, false);
			}
			EndScrollZoomGesture();
			if (changed) MarkSettingsDirty();
			Redraw(false);
			return true;
		}
		for (auto& row : m_contextMenuRows)
			if (!row.separator && row.enabled && contains(row.rect))
			{
				u32 command = row.command;
				CloseContextMenu(false);
				ExecuteContextMenuCommand(command);
				return true;
			}
		if (!contains(m_contextMenuBounds)) CloseContextMenu(true);
		return true;
	}

	void Visualizer::ExecuteContextMenuCommand(u32 command)
	{
		switch (command)
		{
		case Popup_TooltipOpen: m_tooltipActionStatus = OpenSourceFile(m_contextMenuSource) ? TC("") : TC("Could not open here. Right-click the link to copy its path."); break;
		case Popup_TooltipCopyPath: CopyTextToClipboard(m_contextMenuSource.path); break;
		case Popup_TooltipCopySelection: CopyTextToClipboard(GetTooltipCopyText()); break;
		case Popup_TooltipCopyAll: CopyTextToClipboard(GetTooltipCopyText(true)); break;
		case Popup_TooltipSelectAll: SelectAllTooltipText(); break;
		case Popup_BuildStats: ShowBuildStats(); return;
		default: ExecutePlatformMenuCommand(command); return;
		}
		Redraw(false);
	}

	TString Visualizer::GetZoomDisplayValue(ContextMenuZoomKind kind, u32 target)
	{
		StringBuffer<32> value;
		if (kind == ContextMenuZoomKind::Detail)
			value.Appendf(TC("%u px"), m_config.tooltipFontSize);
		else if (kind == ContextMenuZoomKind::Menu)
			value.Appendf(TC("%u px"), m_config.menuFontSize);
		else if (kind == ContextMenuZoomKind::Horizontal)
		{
			double pixelsPerSecond = IsActiveWorkView() ? GetPanelTimeTransform(GetPlayTime()).pixelsPerSecond : double(m_config.horizontalScaleValue * m_zoomValue * 50.0f);
			if (pixelsPerSecond < 10.0) value.Appendf(TC("%.3f px/s"), pixelsPerSecond);
			else if (pixelsPerSecond < 100.0) value.Appendf(TC("%.2f px/s"), pixelsPerSecond);
			else if (pixelsPerSecond < 1000.0) value.Appendf(TC("%.1f px/s"), pixelsPerSecond);
			else value.Appendf(TC("%.0f px/s"), pixelsPerSecond);
		}
		else if (target == 4)
			value.Appendf(TC("%u px"), m_config.graphHeight);
		else if (target == 1)
			value.Appendf(TC("%u px"), m_config.maxActiveProcessHeight);
		else if (target == 2)
			value.Appendf(TC("%u px"), m_config.boxHeight);
		else
			value.Appendf(TC("%u px"), m_config.fontSize);
		return TString(value.data, value.count);
	}

	void Visualizer::ShowZoomFeedback(ContextMenuZoomKind kind, u32 target)
	{
		StringBuffer<96> text;
		if (kind == ContextMenuZoomKind::Detail) text.Append(TCV("Detail text size"));
		else if (kind == ContextMenuZoomKind::Menu) text.Append(TCV("Menu text size"));
		else if (kind == ContextMenuZoomKind::Horizontal) text.Append(TCV("Process horizontal scale"));
		else if (target == 4) text.Append(TCV("Graph height"));
		else if (target == 1 || target == 2) text.Append(TCV("Process zoom"));
		else text.Append(TCV("Interface text size"));
		TString value = GetZoomDisplayValue(kind, target);
		text.Append(TCV("  ")).Append(value);
		m_zoomFeedbackText.assign(text.data, text.count);
		m_zoomFeedbackUntil = GetTime() + MsToTime(1400);
		SchedulePanelAnimation(m_panelAnimationActive);
	}

	bool Visualizer::AdvanceZoomFeedback(u64 now)
	{
		if (m_zoomFeedbackText.empty() || now < m_zoomFeedbackUntil) return false;
		m_zoomFeedbackText.clear();
		m_zoomFeedbackUntil = 0;
		return true;
	}

	void Visualizer::PaintZoomFeedback(PaintContext& context, u64 now)
	{
		#if PLATFORM_LINUX
		if (m_contextMenuOpen)
			return; // Do not paint the transient zoom label over menu rows.
		#endif
		if (m_zoomFeedbackText.empty() || now >= m_zoomFeedbackUntil) return;
		context.SetFont(m_contextMenuFont);
		int textWidth = int(context.GetTextSize(ToView(m_zoomFeedbackText)).cx);
		int width = Min(textWidth + 22, Max(1, m_clientWidth - 20));
		int right = m_clientWidth - 10;
		int height = m_contextMenuFont.height + 14;
		int top = IsActiveWorkView() ? GetPanelHeaderHeight() + 8 : (IsCompactView() ? GetSummaryHeight() + 8 : m_defaultFont.height + 16);
		top = Max(10, Min(top, m_clientHeight - height - 10));
		RECT rect{Max(10, right - width), top, right, top + height};
		u64 fadeDuration = MsToTime(250);
		float fade = float(Min(m_zoomFeedbackUntil - now, fadeDuration)) / float(fadeDuration);
		context.FillRectF(float(rect.left), float(rect.top), float(rect.right), float(rect.bottom), m_tooltipBackgroundBrush, 0.82f * fade);
		context.SetTextColor(m_textColor);
		context.SetTextOpacity(0.95f * fade);
		context.TextInBar(rect.left + 11, rect, ToView(m_zoomFeedbackText), &rect);
		context.SetTextOpacity(1.0f);
	}

	void Visualizer::PaintContextMenu(PaintContext& context)
	{
		if (!m_contextMenuOpen) return;
		context.SetFont(m_contextMenuFont);
		const int rowHeight = m_contextMenuFont.height + 10, separatorHeight = 7, padding = 5;
		const int maxHeight = Max(rowHeight + padding * 2, m_clientHeight - 12), columnGap = 6;
		int columnWidths[4] = {250, 0, 0, 0}, columnHeights[4] = {padding, padding, padding, padding};
		for (auto& zoom : m_contextMenuZoomRows)
		{
			zoom.value = GetZoomDisplayValue(zoom.kind, zoom.target);
			columnWidths[0] = Max(columnWidths[0], int(context.GetTextSize(ToView(zoom.text)).cx + context.GetTextSize(ToView(zoom.value)).cx) + rowHeight * 2 + 44);
			columnHeights[0] += rowHeight;
		}
		if (!m_contextMenuZoomRows.empty() && !m_contextMenuRows.empty()) columnHeights[0] += separatorHeight;
		Vector<u8> displayColumns; displayColumns.resize(m_contextMenuRows.size());
		u8 column = 0, columnCount = 1;
		for (u32 i = 0; i < m_contextMenuRows.size(); ++i)
		{
			auto& row = m_contextMenuRows[i];
			column = Max(column, row.column);
			int itemHeight = row.separator ? separatorHeight : rowHeight;
			if (columnHeights[column] + itemHeight + padding > maxHeight && column < 3) ++column;
			displayColumns[i] = column;
			columnCount = Max(columnCount, u8(column + 1));
			columnHeights[column] += itemHeight;
			#if PLATFORM_LINUX
			if (!row.separator)
			{
				u32 tab=0;
				while(tab<row.text.size() && row.text[tab]!='\t')++tab;
				int textWidth=context.GetTextSize(StringView(row.text.data(),tab)).cx;
				if(tab<row.text.size())
					textWidth+=24+context.GetTextSize(StringView(row.text.data()+tab+1,u32(row.text.size())-tab-1)).cx;
				columnWidths[column]=Max(columnWidths[column],textWidth+42);
			}
			#else
			if (!row.separator) columnWidths[column] = Max(columnWidths[column], int(context.GetTextSize(ToView(row.text)).cx) + 42);
			#endif
		}
		int availableWidth = Max(1, m_clientWidth - 12 - int(columnCount - 1) * columnGap);
		int maxColumnWidth = Max(100, availableWidth / int(columnCount));
		int width = int(columnCount - 1) * columnGap;
		int height = 0;
		for (u8 i = 0; i < columnCount; ++i)
		{
			columnWidths[i] = Min(columnWidths[i], maxColumnWidth);
			width += columnWidths[i];
			height = Max(height, columnHeights[i] + padding);
		}
		int x = Max(6, Min(int(m_contextMenuAnchor.x), m_clientWidth - width - 6));
		int y = Max(6, Min(int(m_contextMenuAnchor.y), m_clientHeight - height - 6));
		m_contextMenuBounds = {x, y, x + width, y + height};
		context.FillRect(m_contextMenuBounds, m_tooltipBackgroundBrush);
		context.SetPen(m_cursorPen);
		context.Rectangle(m_contextMenuBounds.left, m_contextMenuBounds.top, m_contextMenuBounds.right, m_contextMenuBounds.bottom);

		int columnLefts[4] = {x, 0, 0, 0};
		for (u8 i = 1; i < columnCount; ++i) columnLefts[i] = columnLefts[i - 1] + columnWidths[i - 1] + columnGap;
		int rowTops[4] = {y + padding, y + padding, y + padding, y + padding};
		auto button = [&](RECT rect, StringView text, int hover)
		{
			context.FillRect(rect, m_contextMenuHover == hover ? m_traceButtonSelectedBrush : m_traceButtonBrush);
			context.SetPen(m_separatorPen); context.Rectangle(rect.left, rect.top, rect.right, rect.bottom);
			int textWidth = int(context.GetTextSize(text).cx);
			context.TextInBar(rect.left + (rect.right - rect.left - textWidth) / 2, rect, text, &rect);
		};
		for (u32 i = 0; i < m_contextMenuRows.size(); ++i)
		{
			auto& row = m_contextMenuRows[i];
			u8 c = displayColumns[i];
			if (row.separator)
			{
				row.rect = {columnLefts[c] + padding + 5, rowTops[c], columnLefts[c] + columnWidths[c] - padding - 5, rowTops[c] + separatorHeight};
				context.SetPen(m_separatorPen); context.Line(row.rect.left, rowTops[c] + separatorHeight / 2, row.rect.right, rowTops[c] + separatorHeight / 2);
				rowTops[c] += separatorHeight; continue;
			}
			row.rect = {columnLefts[c] + padding, rowTops[c], columnLefts[c] + columnWidths[c] - padding, rowTops[c] + rowHeight};
			if (m_contextMenuHover == int(i)) context.FillRect(row.rect, m_traceButtonSelectedBrush);
			context.SetTextColor(row.enabled && !row.heading ? m_textColor : m_mutedColor);
			if (row.checked)
			{
				context.SetPen(m_textPen);
				int cy = (row.rect.top + row.rect.bottom) / 2;
				context.Line(row.rect.left + 7, cy, row.rect.left + 10, cy + 3);
				context.Line(row.rect.left + 10, cy + 3, row.rect.left + 16, cy - 4);
			}
			#if PLATFORM_LINUX
			u32 tab=0;
			while(tab<row.text.size() && row.text[tab]!='\t')++tab;
			RECT labelClip=row.rect;
			if(tab<row.text.size())
			{
				StringView shortcut(row.text.data()+tab+1,u32(row.text.size())-tab-1);
				int shortcutLeft=Max(row.rect.left+24,row.rect.right-8-context.GetTextSize(shortcut).cx);
				RECT shortcutClip{shortcutLeft,row.rect.top,row.rect.right-8,row.rect.bottom};
				context.TextInBar(shortcutLeft,row.rect,shortcut,&shortcutClip);
				labelClip.right=Max(labelClip.left,shortcutLeft-16);
			}
			context.TextInBar(row.rect.left+(row.heading?8:24),row.rect,StringView(row.text.data(),tab),&labelClip);
			#else
			context.TextInBar(row.rect.left + (row.heading ? 8 : 24), row.rect, ToView(row.text), &row.rect);
			#endif
			rowTops[c] += rowHeight;
		}
		if (!m_contextMenuZoomRows.empty() && !m_contextMenuRows.empty())
		{
			context.SetPen(m_separatorPen);
			context.Line(columnLefts[0] + padding + 5, rowTops[0] + separatorHeight / 2, columnLefts[0] + columnWidths[0] - padding - 5, rowTops[0] + separatorHeight / 2);
			rowTops[0] += separatorHeight;
		}
		for (u32 i = 0; i < m_contextMenuZoomRows.size(); ++i)
		{
			auto& zoom = m_contextMenuZoomRows[i];
			zoom.value = GetZoomDisplayValue(zoom.kind, zoom.target);
			zoom.rect = {columnLefts[0] + padding, rowTops[0], columnLefts[0] + columnWidths[0] - padding, rowTops[0] + rowHeight};
			context.SetTextColor(m_textColor);
			context.TextInBar(zoom.rect.left + 8, zoom.rect, ToView(zoom.text), &zoom.rect);
			int buttonSide = rowHeight - 4;
			zoom.plusRect = {zoom.rect.right - 2 - buttonSide, zoom.rect.top + 2, zoom.rect.right - 2, zoom.rect.bottom - 2};
			zoom.minusRect = {zoom.plusRect.left - 4 - buttonSide, zoom.plusRect.top, zoom.plusRect.left - 4, zoom.plusRect.bottom};
			int valueWidth = int(context.GetTextSize(ToView(zoom.value)).cx);
			zoom.valueRect = {zoom.minusRect.left - 10 - valueWidth, zoom.rect.top, zoom.minusRect.left - 10, zoom.rect.bottom};
			context.SetTextColor(m_mutedColor);
			context.TextInBar(zoom.valueRect.left, zoom.valueRect, ToView(zoom.value), &zoom.valueRect);
			button(zoom.minusRect, TCV("-"), -2 - int(i) * 2); button(zoom.plusRect, TCV("+"), -3 - int(i) * 2);
			rowTops[0] += rowHeight;
		}
		context.SetTextColor(m_textColor);
	}
}
