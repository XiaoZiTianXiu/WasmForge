// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaVisualizer.h"
#include <algorithm>

namespace uba
{
	bool Visualizer::IsCompactView() const
	{
		return m_config.CompactView && !IsActiveWorkView();
	}

	bool Visualizer::NeedsCacheStatusHeading() const
	{
		// Some recordings emit the scheduler counts without UBT's optional heading.
		auto counts = m_traceView.statusMap.find((1ull << 32) | 6);
		if (counts == m_traceView.statusMap.end() || counts->second.text.find(TC("Hits ")) != 0 || counts->second.text.find(TC(" Misses ")) == TString::npos)
			return false;
		for (auto it = m_traceView.statusMap.lower_bound(1ull << 32); it != counts; ++it)
			if (!it->second.text.empty()) return false;
		return true;
	}

	int Visualizer::GetSummaryPrimaryHeight() const
	{
		// Narrow windows put remaining/errors on a second line, ahead of optional metrics.
		return (m_summaryFont.height + 14) * (m_clientWidth < Max(720, m_summaryFont.height * 44) ? 2 : 1);
	}

	RECT Visualizer::GetSummaryButtonRect(u32 button) const
	{
		int width = Max(24, m_defaultFont.height + 12);
		int helpWidth = Max(22, m_defaultFont.height + 10);
		int right = m_clientWidth - 2;
		if (button != Button_Help) right -= helpWidth + 4;
		if (button == Button_Layers) { right -= width + 4; width = m_viewButtonWidth; }
		if (button == Button_Help) width = helpWidth;
		return {Max(0, right - width), 4, Max(0, right), m_summaryFont.height + 9};
	}

	void Visualizer::PaintSummaryButtons(PaintContext& context)
	{
		context.SetFont(m_defaultFont);
		for (u32 button : {Button_Layers, Button_Options, Button_Help})
		{
			RECT r = GetSummaryButtonRect(button);
			bool selected = m_buttonSelected == button || (button == Button_Help && m_helpVisible);
			if (selected) context.FillRect(r, m_traceButtonSelectedBrush);
			context.SetTextColor(selected ? m_textColor : m_mutedColor);
			if (button == Button_Options)
			{
				context.SetPen(selected ? m_textPen : m_checkboxPen);
				int x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2;
				for (int dx : {-5, 0, 5}) context.Line(x + dx, y, x + dx + 1, y);
			}
			else context.TextInBar(button == Button_Help ? (r.left + r.right) / 2 - m_defaultFont.height / 4 : r.left + 6, r, button == Button_Help ? TCV("?") : TCV("View"), &r);
		}
		PaintTraceTabs(context);
	}

	u32 Visualizer::GetSummaryAlertState()
	{
		if (m_traceView.finished)
			return 0; // A completed file must not claim that the scheduler is still acting.
		u64 time = GetPlayTime();
		u32 state = 0;
		if (m_traceView.lastSpawningDelayStartTime && time >= m_traceView.lastSpawningDelayStartTime && time < m_traceView.lastSpawningDelayEndTime)
			state |= Alert_Throttling;
		if (m_traceView.lastKillProcessTime && time >= m_traceView.lastKillProcessTime)
		{
			u64 age = time - m_traceView.lastKillProcessTime;
			if (age < MsToTime(800))
				state |= Alert_Killing;
			else if (age < MsToTime(4000))
				state |= Alert_RecentKill; // Make a brief kill event noticeable without claiming it is ongoing.
		}
		return state;
	}

	int Visualizer::PaintSummaryAlert(PaintContext& context, int infoLeft, int preferredInfoWidth, int right, int top, int bottom, int minimumInfoWidth)
	{
		u32 state = GetSummaryAlertState();
		int available = Max(0, right - infoLeft - 10 - minimumInfoWidth);
		if (!state || !available) return right;
		Font previousFont = context.GetFont();
		context.SetFont(m_defaultFont);
		bool killing = (state & (Alert_Killing | Alert_RecentKill)) != 0;
		const tchar* rawReason = m_traceView.lastKillReason;
		bool memoryKill = killing && (!rawReason || TCV("mem").Equals(rawReason) || TCV("memory").Equals(rawReason));
		const tchar* reason = rawReason;
		if (!reason || TCV("mem").Equals(reason)) reason = TC("memory");
		StringBuffer<> text;
		int width = 0;
		// Reserve the alert before optional stats. Shorten wording on narrow windows,
		// never add height or displace the view/options controls.
		for (int compact = 0; compact != 3; ++compact)
		{
			text.Clear();
			if (killing)
			{
				text.Append((state & Alert_Killing) ? TCV("KILLING") : TCV("RECENT KILL"));
				if (compact < 2) text.Append(TCV(": ")).Append(reason);
			}
			if (state & Alert_Throttling)
			{
				if (text.count) text.Append(TCV(" \u00b7 "));
				text.Append(compact ? TCV("THROTTLING") : TCV("THROTTLING: memory"));
			}
			width = int(context.GetTextSize(text).cx) + 12;
			if (width <= available - preferredInfoWidth) break;
		}
		width = Min(width, available);
		RECT badge{right - width, top, right, bottom};
		context.FillRect(badge, memoryKill ? m_summaryErrorBrush : killing ? m_summaryNeutralBrush : m_summaryWarningBrush);
		context.SetTextColor(memoryKill ? m_textErrorColor : killing ? m_mutedColor : m_textWarningColor);
		RECT clip{badge.left + 6, top, badge.right - 6, bottom};
		RECT textBar = badge; textBar.top += 2; // Font metrics sit optically high in this compact badge.
		context.TextInBar(clip.left, textBar, text, &clip);
		context.SetFont(previousFont);
		return badge.left - 10;
	}

	int Visualizer::GetSummaryHeight()
	{
		int height = GetSummaryPrimaryHeight() + 4;
		if (m_config.showStatus)
		{
			if (!m_traceView.title.empty())
				height += m_defaultFont.height + 2;
			u32 lastRow = ~0u;
			for (auto& kv : m_traceView.statusMap)
				if (!m_traceView.IsCacheStatusRow(kv.first) && !kv.second.text.empty() && u32(kv.first >> 32) != lastRow)
				{
					lastRow = u32(kv.first >> 32);
					height += m_defaultFont.height + 2;
				}
		}
		return height + 5;
	}

	void Visualizer::SyncSessionDisplay()
	{
		size_t previous = m_sessionDisplay.size();
		if (previous >= m_traceView.sessions.size()) return;
		m_sessionDisplay.resize(m_traceView.sessions.size());
		if (m_config.CollapseNewHelpers)
			for (size_t i = Max(size_t(1), previous); i < m_sessionDisplay.size(); ++i) m_sessionDisplay[i].collapseOverride = 1;
	}
	void Visualizer::SetCollapseNewHelpers(bool collapsed)
	{
		SyncSessionDisplay(); // Existing helpers keep their current state; only future arrivals use the new default.
		m_config.CollapseNewHelpers = collapsed;
	}
	bool Visualizer::IsSessionCollapsed(u32 index)
	{
		if (!m_config.showTitleBars || index >= m_traceView.sessions.size())
			return false;
		SyncSessionDisplay();
		int overrideValue = m_sessionDisplay[index].collapseOverride;
		if (overrideValue != -1)
			return overrideValue != 0;
		// Keep the coordinator expanded. A manual expansion always wins over automatic policy.
		return index != 0 && m_config.AutoCollapseDisconnected && m_traceView.sessions[index].disconnectTime != ~u64(0);
	}

	void Visualizer::ToggleSession(u32 index)
	{
		bool collapsed = IsSessionCollapsed(index);
		if (index < m_sessionDisplay.size())
			m_sessionDisplay[index].collapseOverride = collapsed ? 0 : 1;
		Unselect();
		RecalculateLayout();
		Redraw(false);
	}

	void Visualizer::SetAllSessionsCollapsed(bool collapsed)
	{
		SyncSessionDisplay();
		for (size_t i = 1; i < m_traceView.sessions.size(); ++i)
			m_sessionDisplay[i].collapseOverride = collapsed ? 1 : 0;
		Unselect();
		RecalculateLayout();
		Redraw(false);
	}

	void Visualizer::RecalculateLayout()
	{
		auto context = m_backend.CreateContext(m_clientWidth, m_clientHeight);
		HitTestResult result;
		HitTest(result, *context, {-1, -1});
		m_backend.DeleteContext(context);
		m_scrollPosY = Max(Min(0.0f, float(m_clientHeight - m_contentHeight)), Min(0.0f, m_scrollPosY));
		UpdateScrollbars(true);
	}

	void Visualizer::SetGraphHeight(int height)
	{
		u32 value = u32(Max(24, Min(height, 192)));
		if (value == m_config.graphHeight) return;
		m_config.graphHeight = value;
		// Only graph geometry depends on this height; process-label atlases remain warm.
		RecalculateLayout();
		ShowZoomFeedback(ContextMenuZoomKind::Canvas, 4);
		UpdateSelection();
		Redraw(false);
	}

	void Visualizer::PaintSummary(PaintContext& context)
	{
		m_errorCountRect = {};
		int primaryHeight = GetSummaryPrimaryHeight();
		int lineHeight = m_summaryFont.height + 14;
		bool narrow = primaryHeight > lineHeight;
		int controlsLeft = GetTraceControlsRect().left - 8;
		context.SetFont(m_summaryFont);
		context.FillRect({0, 0, m_clientWidth, GetSummaryHeight()}, m_backgroundBrush);
		context.FillRect({0, 0, m_clientWidth, primaryHeight}, m_headerBrush);
		StringBuffer<> value;
		u32 total = m_traceView.progressProcessesTotal, done = GetVisibleProgressDone();
		u32 errors = GetVisibleErrorCount();
		bool cancelled = m_traceView.finished && !errors && IsBuildCancelled();
		if (total)
			value.Appendf(TC("%u / %u"), done, total);
		else
			value.Append(TCV("? / ?"));
		int countWidth = Min(int(context.GetTextSize(value).cx) + 20, Max(0, controlsLeft - 10));
		RECT countRect{10, 4, 10 + countWidth, lineHeight - 5};
		context.FillRect(countRect, errors ? m_summaryErrorBrush : cancelled ? m_summaryNeutralBrush : (total ? m_summaryHealthyBrush : m_traceButtonBrush));
		context.SetTextColor(m_textColor);
		context.TextInBar(20, countRect, value, &countRect);
		int fieldX = narrow ? 10 : countRect.right + 16;
		int fieldTop = narrow ? lineHeight + 4 : 4;
		int fieldBottom = narrow ? primaryHeight - 3 : lineHeight - 5;
		int textRight = narrow ? m_clientWidth - 10 : controlsLeft;
		int preferredInfoWidth = 0;
		if (!narrow && GetSummaryAlertState())
		{
			preferredInfoWidth = int(context.GetTextSize(value.Clear().Appendf(TC("%u errors"), errors)).cx) + 18;
			preferredInfoWidth += int(context.GetTextSize(total ? value.Clear().Appendf(TC("%u left"), total - Min(total, done)) : value.Clear().Append(TCV("total pending"))).cx) + 18;
		}
		int minimumInfoWidth = errors && !narrow ? int(context.GetTextSize(value.Clear().Appendf(TC("%u errors"), errors)).cx) : 0;
		int infoRight = PaintSummaryAlert(context, countRect.right + 16, preferredInfoWidth, controlsLeft, 4, lineHeight - 5, minimumInfoWidth);
		if (!narrow) textRight = infoRight;
		auto field = [&](StringView text, COLORREF color, bool optional = false)
		{
			int width = int(context.GetTextSize(text).cx);
			if (fieldX >= textRight || (optional && fieldX + width > textRight)) return;
			context.SetTextColor(color);
			RECT clip{fieldX, fieldTop, textRight, fieldBottom};
			// Shared baseline for the row; centering each string's own ink lifts the ones with descenders
			const Font& font = context.GetFont();
			int y = fieldTop + (fieldBottom - fieldTop - font.height) / 2 + font.offset;
			context.Text(fieldX, y, text, &clip);
			fieldX += width + 18;
		};
		bool errorsFirst = errors && !narrow && fieldX + preferredInfoWidth > textRight;
		auto errorField = [&]() {
			int left = fieldX;
			field(value.Clear().Appendf(TC("%u errors"), errors), errors ? m_textErrorColor : cancelled ? m_mutedColor : (m_config.DarkMode ? RGB(156, 208, 172) : RGB(18, 114, 55)));
			if (errors && fieldX > left) m_errorCountRect = {left, fieldTop, Min(fieldX - 18, textRight), fieldBottom};
		};
		if (errorsFirst) errorField();
		if (total)
			field(value.Clear().Appendf(TC("%u left"), total - Min(total, done)), m_textColor);
		else
			field(TCV("total pending"), m_mutedColor);
		if (!errorsFirst) errorField();
		context.SetFont(m_defaultFont);
		if (m_config.showProgress && total)
			field(value.Clear().Appendf(TC("%u%%"), u32(100ull * Min(total, done) / total)), m_mutedColor, true);
		if (m_traceView.GetCacheStatus(value.Clear())) field(value, m_mutedColor, true);
		field(ToView(m_paused ? TC("PAUSED") : (m_traceView.finished ? (cancelled ? TC("CANCELLED") : TC("FINISHED")) : (m_replay ? TC("REPLAY") : TC("RUNNING")))), m_mutedColor, true);
		field(value.Clear().Appendf(TC("%u active"), m_traceView.totalProcessActiveCount), m_mutedColor, true);
		field(value.Clear().Appendf(TC("%u helpers / %u seen"), Max(1u, m_traceView.activeSessionCount) - 1, u32(m_traceView.sessions.size()) - 1), m_mutedColor, true);
		auto& host = m_traceView.sessions[0];
		if (host.memTotal && !host.memAvail.empty())
			field(value.Clear().Appendf(TC("Mem %u%%"), u32(100ull * (host.memTotal - Min(host.memTotal, host.memAvail.back())) / host.memTotal)), m_mutedColor, true);
		if (m_config.showProgress && total)
		{
			int width = int(u64(m_clientWidth) * Min(done, total) / total);
			context.FillRect({ 0, primaryHeight - 2, width, primaryHeight }, errors ? m_processBrushes[0].error : cancelled ? m_summaryNeutralBrush : m_processBrushes[0].success);
		}
		PaintSummaryButtons(context);

		context.SetFont(m_defaultFont);

		m_statusLinks.clear();
		int y = primaryHeight + 4;
		if (m_config.showStatus)
		{
			// Columns 6-9 are the common label/value stop used by Horde,
			// SharedMemory and similar compact rows. Normalize them to one fixed
			// position: deriving it from currently visible labels makes live text
			// jump whenever a longer row appears or disappears. Wider diagnostic
			// table columns retain their recorded positions.
			const int statusValueX = 5 + 9 * m_defaultFont.height;

			if (!m_traceView.title.empty())
			{
				int x = 5 + m_defaultFont.height;
				RECT r{x, y, m_clientWidth - 5, y + m_defaultFont.height + 2};
				context.SetTextColor(m_textColor);
				context.TextInBar(x, r, m_traceView.title, &r);
				y = r.bottom;
			}

			u32 lastRow = ~0u;
			for (auto& kv : m_traceView.statusMap)
			{
				auto& status = kv.second;
				if (status.text.empty() || m_traceView.IsCacheStatusRow(kv.first))
					continue;
				u32 row = u32(kv.first >> 32);
				if (lastRow != ~0u && row != lastRow)
					y += m_defaultFont.height + 2;
				lastRow = row;
				if (row == 1 && u32(kv.first) == 6 && NeedsCacheStatusHeading())
				{
					context.SetTextColor(m_mutedColor);
					context.Text(5 + m_defaultFont.height, y, TCV("Cache"), nullptr);
				}
				const u32 column = u32(kv.first);
				int x = 5 + int(column) * m_defaultFont.height;
				bool compactValue = column >= 6 && column <= 9;
				if (compactValue)
				{
					auto label = m_traceView.statusMap.find((u64(row) << 32) | 1);
					compactValue = label != m_traceView.statusMap.end() && !label->second.text.empty() && !m_traceView.IsCacheStatusRow(label->first);
					if (compactValue) x = statusValueX;
				}
				context.SetTextColor(status.type == LogEntryType_Error ? m_textErrorColor : (status.type == LogEntryType_Warning ? m_textWarningColor : m_mutedColor));
				RECT r{x, y, m_clientWidth - 5, y + m_defaultFont.height + 2};
				if (column == 1)
				{
					auto valueIt = m_traceView.statusMap.lower_bound((u64(row) << 32) | 6);
					if (valueIt != m_traceView.statusMap.end() && u32(valueIt->first >> 32) == row && u32(valueIt->first) <= 9 && !valueIt->second.text.empty())
						r.right = Min(int(r.right), statusValueX - Max(4, m_defaultFont.height / 4));
				}
				bool linkHovered = false;
				if (!status.link.empty())
				{
					RECT link = r;
					link.right = Min(int(r.right), x + int(context.GetTextSize(status.text).cx));
					if ((linkHovered = BeginStatusLink(context, link, status.link)))
						context.SetFont(m_defaultFont, true);
				}
				context.TextInBar(x, r, status.text, &r);
				if (linkHovered)
					context.SetFont(m_defaultFont);
			}
		}
		context.SetPen(m_separatorPen);
		context.Line(0, GetSummaryHeight() - 1, m_clientWidth, GetSummaryHeight() - 1);
		context.SetTextColor(m_textColor);
	}

	RECT Visualizer::GetSessionInfoRect(int top) const
	{
		int center = top + m_sessionStepY / 2;
		int side = Max(20, m_defaultFont.height + 7);
		int width = Max(36, m_defaultFont.height * 3);
		int left = IsCompactView() ? 34 : Max(5, m_clientWidth - width - side - 12);
		return {left, center - side / 2, left + width, center - side / 2 + side};
	}
	RECT Visualizer::GetSessionLinkRect(u32 index, int top) const
	{
		auto info = GetSessionInfoRect(top);
		#if PLATFORM_LINUX
		int side = info.bottom - info.top; // Match the Info button's target height.
		#else
		int side = Max(8, m_defaultFont.height - 3);
		#endif
		int unit = Max(6, (m_defaultFont.height + 1) / 2);
		int nameLeft = info.right + 8;
		int nameRight = nameLeft + 18 * unit;
		int nameWidth = index < m_traceView.sessions.size() ? int(m_traceView.sessions[index].fullNameWidth) : 0;
		int left = Min(nameLeft + nameWidth + 5, nameRight - side - 8);
		int center = top + m_sessionStepY / 2;
		return {left, center - side / 2, left + side, center - side / 2 + side};
	}
	StringView Visualizer::GetSessionLink(u32 index) const
	{
		if (index < m_traceView.sessions.size())
			for (auto& info : m_traceView.sessions[index].infos)
				if (!info.hyperlink.empty()) return ToView(info.hyperlink);
		return {};
	}

	// Links come from trace text, so only web links reach the platform opener.
	bool Visualizer::OpenSelectedHyperLink()
	{
		const TString& url = m_hyperLinkSelected;
		if (url.compare(0, 7, TC("http://")) != 0 && url.compare(0, 8, TC("https://")) != 0)
			return false;
		return OpenHyperLink(url);
	}

	// HitTest marks the entire session header as a collapse target, except
	// its info/link buttons, which are clickable in their own right.
	bool Visualizer::IsClickableHovered() const
	{
		return m_buttonSelected != ~0u || !m_hyperLinkSelected.empty() || m_traceButtonSelected != ~0u ||
			m_sessionInfoSelected || m_sessionCollapseSelected || m_errorsSelected;
	}

	void Visualizer::HitTestStatusLinks(HitTestResult& outResult, const POINT& pos) const
	{
		for (auto& link : m_statusLinks)
			if (pos.x >= link.rect.left && pos.x < link.rect.right && pos.y >= link.rect.top && pos.y < link.rect.bottom)
				outResult.hyperLink = link.link;
	}

	// Records the link's hit rectangle for HitTest and, while it is hovered,
	// paints the trace-button highlight behind it. Returns true when hovered so
	// the caller can underline the text it draws next.
	bool Visualizer::BeginStatusLink(PaintContext& context, const RECT& rect, const TString& link)
	{
		m_statusLinks.push_back({rect, link});
		if (m_contextMenuOpen || link != m_hyperLinkSelected)
			return false;
		context.FillRect(rect, m_traceButtonSelectedBrush);
		context.SetTextColor(m_textColor);
		return true;
	}

	void Visualizer::PaintSessionInfoButton(PaintContext& context, u32 index, int top)
	{
		RECT info = GetSessionInfoRect(top);
		bool selected = !m_contextMenuOpen && m_sessionSelectedIndex == index && m_sessionInfoSelected;
		context.FillRect(info, selected ? m_traceButtonSelectedBrush : m_traceButtonBrush);
		context.SetFont(m_defaultFont);
		context.SetTextColor(selected ? m_textColor : m_mutedColor);
		int textWidth = int(context.GetTextSize(TCV("Info")).cx);
		context.TextInBar(info.left + (info.right - info.left - textWidth) / 2, info, TCV("Info"));
	}

	void Visualizer::PaintSessionLinkButton(PaintContext& context, u32 index, int top)
	{
		if (GetSessionLink(index).count)
		{
			RECT link = GetSessionLinkRect(index, top);
			#if PLATFORM_LINUX
			bool selected = !m_contextMenuOpen && m_sessionSelectedIndex == index && !m_hyperLinkSelected.empty();
			context.FillRect(link,selected?m_traceButtonSelectedBrush:m_traceButtonBrush);
			context.SetPen(selected?m_textPen:m_checkboxPen);
			int edge=Max(5,m_defaultFont.height-4);
			int x=link.left+(link.right-link.left-edge)/2, y=link.top+(link.bottom-link.top-edge)/2;
			#else
			if (!m_contextMenuOpen && m_sessionSelectedIndex == index && !m_hyperLinkSelected.empty()) context.FillRect(link, m_traceButtonSelectedBrush);
			context.SetPen(m_textPen);
			int x = link.left + 2, y = link.top + 2;
			// External-link arrow: native line geometry, no icon font or bitmap dependency.
			int edge = Max(5, int(link.right - link.left - 4));
			#endif
			context.Line(x, y + 2, x, y + edge); context.Line(x, y + edge, x + edge, y + edge);
			context.Line(x + edge, y + edge, x + edge, y + edge - 2);
			context.Line(x + 2, y + edge - 2, x + edge + 1, y - 1);
			context.Line(x + edge - 2, y - 1, x + edge + 1, y - 1); context.Line(x + edge + 1, y - 1, x + edge + 1, y + 2);
		}
	}

	void Visualizer::PaintSessionHeader(PaintContext& context, TraceView::Session& session, u32 index, int top)
	{
		bool disconnected = index != 0 && session.disconnectTime != ~u64(0);
		bool collapsed = IsSessionCollapsed(index);
		RECT r{0, top, m_clientWidth, top + m_sessionStepY};
		bool selected = !m_contextMenuOpen && m_sessionSelectedIndex == index;
		context.FillRect(r, selected ? m_traceButtonBrush : m_headerBrush);
		if (index != 0)
		{
			const float scaleX = 50.0f * m_zoomValue * m_config.horizontalScaleValue;
			const int origin = int(m_scrollPosX) + m_progressRectLeft;
			const u64 playTime = GetPlayTime();
			for (auto& span : session.connectedSpans)
			{
				u64 stop = span.stop == ~u64(0) ? playTime : span.stop;
				if (stop <= span.start) continue;
				int left = Max(0, origin + int(float(TimeToS(span.start)) * scaleX));
				int right = Min(m_clientWidth, origin + int(float(TimeToS(stop)) * scaleX));
				if (right > left) context.FillRect({left, top + 1, right, r.bottom - 1}, m_sessionConnectedBrush[selected ? 1 : 0]);
			}
		}
		context.SetPen(m_separatorPen);
		context.Line(0, top, m_clientWidth, top);
		context.SetPen(m_textPen);
		int cy = top + m_sessionStepY / 2;
		if (collapsed)
		{
			context.Line(9, cy - 3, 13, cy);
			context.Line(13, cy, 9, cy + 3);
		}
		else
		{
			context.Line(8, cy - 2, 12, cy + 2);
			context.Line(12, cy + 2, 16, cy - 2);
		}
		context.FillRect({23, cy - 3, 29, cy + 3}, m_sessionStatusBrush[disconnected ? 0 : 1]);
		// A dedicated, fixed-size info target; the rest of the header never opens a hover report.
		PaintSessionInfoButton(context, index, top);
		const int contentRight = PaintSessionFilterCount(context, index, top, m_clientWidth - 8);
		int x = GetSessionInfoRect(top).right + 8;
		auto text = [&](StringView value, COLORREF color)
		{
			if (x >= contentRight)
				return;
			context.SetTextColor(color);
			RECT clip{x, top + 4, contentRight, r.bottom};
			context.Text(x, top + 4, value, &clip);
			x += context.GetTextSize(value).cx + 20;
		};
		auto metric = [&](StringView value, COLORREF color)
		{
			if (x + 9 >= contentRight) return;
			// Keep the numbers neutral. A tiny series key preserves graph correlation.
			context.SetPen(color == m_cpuColor ? m_cpuPen : color == m_memColor ? m_memPen : color == m_recvColor ? m_recvPen : m_sendPen);
			context.Line(x, cy, x + 4, cy);
			x += 9;
			text(value, m_mutedColor);
		};
		StringBuffer<> value;
		if (index != 0)
		{
			// Helpers form a dense comparison table. Fixed rails keep changing names,
			// counts and transfer totals from pushing every later value sideways.
			// The local coordinator deliberately stays compact because it omits the
			// helper-only transfer fields.
			x = GetSessionInfoRect(top).right + 8;
			const int unit = Max(6, (m_defaultFont.height + 1) / 2);
			auto column = [&](StringView columnValue, COLORREF color, int width)
			{
				if (x < contentRight && columnValue.count)
				{
					context.SetTextColor(color);
					RECT clip{x, top + 4, Min(contentRight, x + width - 5), r.bottom};
					if (clip.right > clip.left) context.Text(x, top + 4, columnValue, &clip);
				}
				x += width;
			};
			auto metricColumn = [&](StringView columnValue, COLORREF color, int width)
			{
				if (x < contentRight)
				{
					context.SetPen(color == m_cpuColor ? m_cpuPen : color == m_memColor ? m_memPen : color == m_recvColor ? m_recvPen : m_sendPen);
					context.Line(x, cy, x + 4, cy);
					int textX = x + 9;
					context.SetTextColor(m_mutedColor);
					RECT clip{textX, top + 4, Min(contentRight, x + width - 5), r.bottom};
					if (clip.right > clip.left) context.Text(textX, top + 4, columnValue, &clip);
				}
				x += width;
			};

			session.fullNameWidth = u32(context.GetTextSize(ToView(session.name.c_str())).cx);
			#if PLATFORM_LINUX
			if(GetSessionLink(index).count)
			{
				RECT clip{x,top+4,Min(contentRight,GetSessionLinkRect(index,top).left-4),r.bottom};
				context.SetTextColor(m_mutedColor);
				if(clip.right>clip.left)context.Text(x,top+4,ToView(session.name.c_str()),&clip);
				x+=18*unit;
			}
			else
				column(ToView(session.name.c_str()),m_mutedColor,18*unit);
			#else
			column(ToView(session.name.c_str()), m_mutedColor, 18 * unit);
			#endif
			PaintSessionLinkButton(context, index, top);
			if (disconnected) value.Appendf(TC("Disconnected  %u done"), session.processExitedCount);
			else value.Appendf(TC("%u done"), session.processExitedCount);
			column(value, m_mutedColor, 22 * unit);
			if (m_sessionHeaderHasErrors)
			{
				if (session.processErrorCount) column(value.Clear().Appendf(TC("%u %s"), session.processErrorCount, session.processErrorCount == 1 ? TC("error") : TC("errors")), m_textErrorColor, 8 * unit);
				else column(TCV(""), m_textErrorColor, 8 * unit);
			}
			if (m_sessionHeaderHasProxy)
			{
				if (session.proxyCreated)
				{
					if (session.proxyName.empty()) column(TCV("Proxy host"), m_textColor, 21 * unit);
					else column(value.Clear().Appendf(TC("Proxy host: %s"), session.proxyName.c_str()), m_textColor, 21 * unit);
				}
				else
				{
					if (session.proxyName.empty()) column(TCV(""), m_mutedColor, 21 * unit);
					else column(value.Clear().Appendf(TC("Proxy: %s"), session.proxyName.c_str()), m_mutedColor, 21 * unit);
				}
			}
			// Network counters are recorded by the coordinator. Present both counts
			// and bytes from the helper row's point of view.
			u64 recvBytes = session.networkSend.empty() ? 0 : session.networkSend.back();
			u64 sendBytes = session.networkRecv.empty() ? 0 : session.networkRecv.back();
			if (session.fetchedFilesCount || recvBytes) column(value.Clear().Appendf(TC("Recv %u files / %s"), session.fetchedFilesCount, BytesToText(recvBytes).str), m_mutedColor, 24 * unit);
			else column(TCV(""), m_mutedColor, 24 * unit);
			if (session.storedFilesCount || sendBytes) column(value.Clear().Appendf(TC("Sent %u files / %s"), session.storedFilesCount, BytesToText(sendBytes).str), m_mutedColor, 23 * unit);
			else column(TCV(""), m_mutedColor, 23 * unit);
			if (!disconnected) column(value.Clear().Appendf(TC("%u active"), session.processActiveCount), m_textColor, 10 * unit);
			else column(TCV(""), m_textColor, 10 * unit);
			if (!disconnected && !session.cpuLoad.empty()) metricColumn(value.Clear().Appendf(TC("CPU %.0f%%"), double(session.cpuLoad.back() * 100.0f)), m_cpuColor, 11 * unit);
			else x += 11 * unit;
			if (!disconnected && session.memTotal && !session.memAvail.empty()) metricColumn(value.Clear().Appendf(TC("Mem %s"), BytesToText(session.memTotal - Min(session.memTotal, session.memAvail.back())).str), m_memColor, 12 * unit);
			else x += 12 * unit;
			if (!session.notification.empty()) text(session.notification, m_textWarningColor);
			context.SetTextColor(m_textColor);
			return;
		}
		session.fullNameWidth = u32(context.GetTextSize(ToView(session.name.c_str())).cx);
		#if PLATFORM_LINUX
		if(GetSessionLink(index).count)
		{
			RECT link=GetSessionLinkRect(index,top);
			RECT clip{x,top+4,Min(contentRight,link.left-4),r.bottom};
			context.SetTextColor(disconnected?m_mutedColor:m_textColor);
			if(clip.right>clip.left)context.Text(x,top+4,ToView(session.name.c_str()),&clip);
			x=link.right+10;
		}
		else
			text(ToView(session.name.c_str()),disconnected?m_mutedColor:m_textColor);
		#else
		text(ToView(session.name.c_str()), disconnected ? m_mutedColor : m_textColor);
		#endif
		PaintSessionLinkButton(context, index, top);
		if (GetSessionLink(index).count) x = Max(x, int(GetSessionLinkRect(index, top).right) + 10);
		if (disconnected) value.Appendf(TC("Disconnected   %u done"), session.processExitedCount);
		else if (index == 0) value.Appendf(TC("Local   %u done"), session.processExitedCount);
		else value.Appendf(TC("%u done"), session.processExitedCount);
		text(value, m_mutedColor);
		if (session.processErrorCount)
			text(value.Clear().Appendf(TC("%u %s"), session.processErrorCount, session.processErrorCount == 1 ? TC("error") : TC("errors")), m_textErrorColor);
		if (session.proxyCreated)
		{
			if (session.proxyName.empty()) text(TCV("Proxy host"), m_textColor);
			else text(value.Clear().Appendf(TC("Proxy host: %s"), session.proxyName.c_str()), m_textColor);
		}
		else if (!session.proxyName.empty())
			text(value.Clear().Appendf(TC("Proxy: %s"), session.proxyName.c_str()), m_mutedColor);
		if (!disconnected)
		{
			text(value.Clear().Appendf(TC("%u active"), session.processActiveCount), m_textColor);
			if (!session.cpuLoad.empty())
				metric(value.Clear().Appendf(TC("CPU %.0f%%"), double(session.cpuLoad.back() * 100.0f)), m_cpuColor);
			if (session.memTotal && !session.memAvail.empty())
				metric(value.Clear().Appendf(TC("Mem %s"), BytesToText(session.memTotal - Min(session.memTotal, session.memAvail.back())).str), m_memColor);
		}
		if (!session.notification.empty())
			text(session.notification, m_textWarningColor);
		context.SetTextColor(m_textColor);
	}
}
