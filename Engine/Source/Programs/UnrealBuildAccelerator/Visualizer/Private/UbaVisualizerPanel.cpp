// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"
#include <algorithm>
#include <cmath>

namespace uba
{
	static constexpr int PanelStatusTopPadding = 1;

	static float PanelEase(float value)
	{
		value = Max(0.0f, Min(value, 1.0f));
		return value * value * (3.0f - 2.0f * value);
	}

	bool Visualizer::IsActiveWorkView() const { return m_config.ActiveWorkView; }
	bool Visualizer::WantsPanelMotion() const
	{
		bool hasActiveWork = false;
		for (auto row : m_panelOrder) if (row->seen) { hasActiveWork = true; break; }
		return IsActiveWorkView() && m_config.AnimateActiveWork && m_panelAnimationsAllowed && m_autoScroll && m_config.AutoScaleHorizontal &&
			!m_paused && !m_traceView.finished && hasActiveWork;
	}
	Visualizer::PanelTimeTransform Visualizer::GetPanelTimeTransform(u64 playTime) const
	{
		PanelTimeTransform transform;
		transform.offset = 16.0 + double(m_scrollPosX);
		transform.pixelsPerSecond = 50.0 * double(m_zoomValue) * double(m_config.horizontalScaleValue);
		if (m_autoScroll && m_config.AutoScaleHorizontal && !m_traceView.finished)
		{
			double seconds = Max(double(playTime) / double(GetFrequency()), 20.0 / double(m_zoomValue));
			transform.pixelsPerSecond = Max(double(Max(1, m_clientWidth - 18)) / seconds, 0.05 * double(m_zoomValue));
			transform.offset = 16.0;
		}
		transform.pixelsPerTick = transform.pixelsPerSecond / double(GetFrequency());
		return transform;
	}

	void Visualizer::PaintPanelTimeline(PaintContext& context, const PanelTimeTransform& transform, u64 playTime)
	{
		int top = m_clientHeight - GetTimelineHeight();
		RECT clip{0, top - 25, m_clientWidth, m_clientHeight};
		context.PushClip(clip);
		context.SetSmoothGeometry(true); context.SetSmoothText(true);
		context.SetFont(m_timelineFont); context.SetTextColor(m_mutedColor); context.SetPen(m_checkboxPen);
		double major = 5;
		while (major * transform.pixelsPerSecond < 65) major *= major < 10 ? 2 : 3;
		double minor = major / 5;
		u64 first = u64(Max(0.0, floor((16.0 - transform.offset) / transform.pixelsPerSecond / minor)));
		for (u64 tick = first; tick < first + 1024; ++tick)
		{
			double seconds = double(tick) * minor;
			double x = transform.offset + seconds * transform.pixelsPerSecond;
			if (x >= m_clientWidth) break;
			bool label = tick % 5 == 0;
			context.LineF(float(x), float(top), float(x), float(top + (label ? 8 : 4)));
			if (label)
			{
				StringBuffer<> text;
				u64 s = u64(seconds + 0.5);
				if (s && s % 60 == 0) text.Appendf(TC("%llum"), s / 60); else text.AppendValue(s);
				float left = float(x - double(context.GetTextSize(text).cx) * 0.5);
				context.TextF(left, float(top + 8), text, &clip);
			}
		}
		float end = float(transform.ToX(playTime));
		context.LineF(end, float(top - 25), end, float(top));
		context.SetSmoothText(false); context.SetSmoothGeometry(false); context.PopClip();
		context.SetTextColor(m_textColor);
	}

	u32 Visualizer::GetVisibleErrorCount() const
	{
		u32 reported = m_traceView.progressErrorCount;
		if (!reported || !m_traceView.processCancellationCount) return reported;
		// Some build frontends add every Ctrl-C cleanup exit to the progress error
		// counter. Preserve all failures for which the trace has an actual failed
		// process, and remove only the remaining cancellation-shaped excess.
		u32 recordedFailures = Min(reported, u32(m_traceView.failedProcesses.size()));
		return Max(recordedFailures, reported - Min(reported, m_traceView.processCancellationCount));
	}

	u32 Visualizer::GetVisibleProgressDone() const
	{
		u32 done = m_traceView.progressProcessesDone;
		// Ctrl-C cleanup can make the build frontend report every queued action as
		// done. Once that is confirmed as cancellation rather than a real failure,
		// retain the last trustworthy progress value from before the error burst.
		if (m_traceView.finished && !GetVisibleErrorCount() && m_traceView.processCancellationObserved &&
			m_traceView.progressErrorCount && IsBuildCancelled())
			done = m_traceView.progressProcessesDoneBeforeFirstError;
		return Min(done, m_traceView.progressProcessesTotal);
	}

	bool Visualizer::IsBuildCancelled() const
	{
		bool remaining = m_traceView.progressProcessesTotal && m_traceView.progressProcessesDone < m_traceView.progressProcessesTotal;
		bool unresolved = !m_trace.m_activeProcesses.empty() || m_traceView.unfinishedProcessesAtEnd;
		bool cancellationInflatedErrors = m_traceView.processCancellationObserved && GetVisibleErrorCount() < m_traceView.progressErrorCount;
		return ((!m_traceView.progressProcessesTotal || remaining) &&
			((m_traceView.endMarkerSeen && (remaining || unresolved)) || (m_traceView.processCancellationObserved && !unresolved))) ||
			(m_traceView.finished && cancellationInflatedErrors);
	}

	StringView Visualizer::GetPanelWatermarkText() const
	{
		if (!m_traceView.finished) return m_paused ? TCV("Paused") : TCV("In Progress");
		if (GetVisibleErrorCount()) return TCV("Error");
		bool remaining = m_traceView.progressProcessesTotal && m_traceView.progressProcessesDone < m_traceView.progressProcessesTotal;
		bool unresolved = !m_trace.m_activeProcesses.empty() || m_traceView.unfinishedProcessesAtEnd;
		// Older traces have no build-level cancellation event. A recorded early end
		// with unfinished work is the best available signal; bare EOF/disconnection
		// with unresolved processes remains Incomplete. Completed retries/races win
		// over an earlier individual cancellation.
		if (IsBuildCancelled()) return TCV("Cancelled");
		// A quiet scheduling gap or an unfinished recording is not a successful build.
		if (unresolved || remaining) return TCV("Incomplete");
		return TCV("Success");
	}

	void Visualizer::PaintPanelWatermark(PaintContext& context, const RECT& canvas)
	{
		int width = canvas.right - canvas.left, height = canvas.bottom - canvas.top;
		if (width < 32 || height < 24) return;
		StringView text = GetPanelWatermarkText();
		if (m_watermarkCanvasWidth != width || m_watermarkCanvasHeight != height || !text.Equals(m_watermarkText.c_str()))
		{
			m_watermarkCanvasWidth = width; m_watermarkCanvasHeight = height;
			m_watermarkText.assign(text.data, text.count);
			int targetInkHeight = Max(1, height / 3), fontHeight = targetInkHeight;
			for (int attempt = 0; attempt != 3; ++attempt)
			{
				if (m_panelWatermarkFont.handle) m_backend.DeleteFont(m_panelWatermarkFont.handle);
				m_panelWatermarkFont = {m_backend.CreateWatermarkFont(fontHeight), 0, fontHeight, 0};
				int ink = Max(1, m_backend.GetFontInkHeight(m_panelWatermarkFont, text));
				m_watermarkTextWidth = m_backend.GetFontTextWidth(m_panelWatermarkFont, text);
				float scale = Min(float(targetInkHeight) / float(ink), float(width - 24) / float(Max(1, m_watermarkTextWidth)));
				int fitted = Max(1, int(float(fontHeight) * scale));
				if (fitted == fontHeight || attempt == 2) break;
				fontHeight = fitted;
			}
		}
		COLORREF tint = m_textColor;
		if (text.Equals(TC("Success"))) tint = m_config.DarkMode ? RGB(115, 185, 145) : RGB(35, 105, 65);
		else if (text.Equals(TC("Error"))) tint = m_config.DarkMode ? RGB(225, 115, 115) : RGB(150, 45, 45);
		auto channel = [&](int shift) { return (((m_canvasColor >> shift) & 255) * 85 + ((tint >> shift) & 255) * 15) / 100; };
		// Preblend a solid color. No transparent layer, effects, extra timer or idle redraws.
		context.SetTextColor(RGB(channel(0), channel(8), channel(16)));
		context.SetFont(m_panelWatermarkFont);
		context.TextInBar(canvas.left + (width - m_watermarkTextWidth) / 2, canvas, text, &canvas);
		context.SetFont(m_panelFont); context.SetTextColor(m_processTextColor);
	}

	void Visualizer::SetActiveWorkView(bool active)
	{
		if (active == IsActiveWorkView()) return;
		if (active)
		{
			m_overviewScrollX = m_scrollPosX; m_overviewScrollY = m_scrollPosY;
			m_overviewScale = m_config.horizontalScaleValue;
			m_scrollPosX = m_scrollPosY = 0;
		}
		else
		{
			m_scrollPosX = m_overviewScrollX; m_scrollPosY = m_overviewScrollY;
			m_config.horizontalScaleValue = m_overviewScale;
		}
		m_config.ActiveWorkView = active;
		m_selectionPinned = false;
		Unselect();
		m_panelOrder.clear(); m_panelRows.clear();
		m_panelAnimationActive = false;
		SchedulePanelAnimation(false);
		UpdateProcessFont();
		if (active) SyncActiveWorkView(GetTime(), false);
		RecalculateLayout();
		Redraw(false);
	}

	int Visualizer::GetPanelHeaderHeight()
	{
		int height = m_defaultFont.height + 16;
		int lineCount = m_traceView.title.empty() ? 0 : 1;
		auto horde = m_traceView.statusMap.find((10ull << 32) | 6);
		if (horde != m_traceView.statusMap.end() && !horde->second.text.empty()) ++lineCount;
		if (lineCount) height += PanelStatusTopPadding + lineCount * (m_defaultFont.height + 3);
		return height;
	}

	bool Visualizer::AdvancePanelAnimation(u64 now)
	{
		bool changed = false;
		m_panelAnimationActive = false;
		for (auto& pair : m_panelRows)
		{
			auto& row = pair.second;
			if (row.transitionStart)
			{
				float t = now >= row.transitionStart ? float(TimeToS(now - row.transitionStart)) / 0.22f : 0.0f;
				float blend = PanelEase(t);
				row.y = row.fromY + (row.targetY - row.fromY) * blend;
				row.height = row.fromHeight + (row.targetHeight - row.fromHeight) * blend;
				row.opacity = row.fromOpacity + (row.targetOpacity - row.fromOpacity) * blend;
				changed = true;
				if (t >= 1.0f)
				{
					row.y = row.targetY; row.height = row.targetHeight; row.opacity = row.targetOpacity;
					row.transitionStart = 0;
				}
				else m_panelAnimationActive = true;
			}
			// Height decides whether text fits, not its final brightness. Once readable,
			// fade to full opacity even when the row remains exactly at the threshold.
			float target = row.seen && row.height >= float(m_panelSmallFont.height - 1) ? 1.0f : 0.0f;
			if (!m_config.AnimateActiveWork || !m_panelAnimationsAllowed)
			{
				changed |= row.labelOpacity != target;
				row.labelOpacity = row.targetLabelOpacity = target; row.labelTransitionStart = 0;
			}
			else if (row.targetLabelOpacity != target)
			{
				row.fromLabelOpacity = row.labelOpacity; row.targetLabelOpacity = target;
				row.labelTransitionStart = now;
			}
			if (row.labelTransitionStart)
			{
				float t = now >= row.labelTransitionStart ? float(TimeToS(now - row.labelTransitionStart)) / 0.18f : 0.0f;
				row.labelOpacity = row.fromLabelOpacity + (row.targetLabelOpacity - row.fromLabelOpacity) * PanelEase(t);
				changed = true;
				if (t >= 1.0f) { row.labelOpacity = row.targetLabelOpacity; row.labelTransitionStart = 0; }
				else m_panelAnimationActive = true;
			}
		}
		m_panelOrder.erase(std::remove_if(m_panelOrder.begin(), m_panelOrder.end(), [](PanelRow* row) { return !row->seen && !row->transitionStart; }), m_panelOrder.end());
		for (auto it = m_panelRows.begin(); it != m_panelRows.end();)
			if (!it->second.seen && !it->second.transitionStart) it = m_panelRows.erase(it);
			else ++it;
		return changed;
	}

	void Visualizer::SyncActiveWorkView(u64 now, bool animate)
	{
		if (!IsActiveWorkView()) return;
		AdvancePanelAnimation(now);
		animate &= m_config.AnimateActiveWork && m_panelAnimationsAllowed;
		bool firstLayout = m_panelRows.empty();
		for (auto& pair : m_panelRows) pair.second.seen = false;
		u32 activeWorkCount = 0;
		for (auto& pair : m_trace.m_activeProcesses)
		{
			auto& process = m_traceView.GetProcess(pair.second);
			// Reused workers remain alive while waiting for another task. Also guard
			// against a stale active-map location whose process record has already
			// stopped; those show up as zero-valued placeholder bars otherwise.
			// Both remain useful diagnostic history in Overview, but neither is work
			// currently executing in the focused Active Work presentation.
			if (process.isIdle || process.stop != ~u64(0)) continue;
			++activeWorkCount;
			auto inserted = m_panelRows.try_emplace(pair.first);
			auto& row = inserted.first->second;
			if (inserted.second || !(row.location == pair.second))
			{
				row = {};
				row.id = pair.first; row.location = pair.second; row.start = process.start;
				row.label = process.description;
				if (process.isRemote) { row.label += TC(" ["); row.label += m_traceView.GetSession(pair.second).name; row.label += TC("]"); }
			}
			row.seen = true;
		}
		m_panelOrder.clear();
		for (auto& pair : m_panelRows) m_panelOrder.push_back(&pair.second);
		std::sort(m_panelOrder.begin(), m_panelOrder.end(), [](PanelRow* a, PanelRow* b) { return a->start != b->start ? a->start < b->start : a->id < b->id; });
		const int top = GetPanelHeaderHeight();
		float available = float(Max(0, m_clientHeight - top - GetTimelineHeight() - 4));
		float count = Max(1.0f, float(activeWorkCount));
		float gap = Min(1.0f, available / count * 0.15f);
		float step = Min(float(m_config.maxActiveProcessHeight) + gap, available / count);
		float y = float(top);
		for (auto row : m_panelOrder)
		{
			float targetY = row->seen ? y : row->y;
			float targetHeight = row->seen ? Max(0.0f, step - gap) : 0.0f;
			float targetOpacity = row->seen ? 1.0f : 0.0f;
			if (row->seen) y += step;
			if (!animate || firstLayout)
			{
				row->y = targetY; row->height = targetHeight; row->opacity = targetOpacity;
				row->transitionStart = 0;
				row->labelOpacity = row->targetLabelOpacity = row->seen && targetHeight >= float(m_panelSmallFont.height - 1) ? 1.0f : 0.0f;
				row->labelTransitionStart = 0;
			}
			else if (row->targetY != targetY || row->targetHeight != targetHeight || row->targetOpacity != targetOpacity)
			{
				if (row->height == 0.0f && row->opacity == 0.0f) row->y = targetY;
				row->fromY = row->y; row->fromHeight = row->height; row->fromOpacity = row->opacity;
				row->transitionStart = now;
			}
			row->targetY = targetY; row->targetHeight = targetHeight; row->targetOpacity = targetOpacity;
		}
		m_panelLayoutHeight = m_clientHeight; m_panelLayoutWidth = m_clientWidth;
		m_panelLayoutHeader = top; m_panelLayoutMaxHeight = m_config.maxActiveProcessHeight;
		AdvancePanelAnimation(now);
		SchedulePanelAnimation(m_panelAnimationActive);
	}

	void Visualizer::HitTestActiveWorkView(HitTestResult& result, const POINT& point)
	{
		m_progressRectLeft = 16;
		m_contentHeight = m_clientHeight;
		const auto transform = GetPanelTimeTransform(GetPlayTime());
		m_contentWidth = Max(m_clientWidth, int(transform.ToX(GetPlayTime()) - m_scrollPosX));
		result.section = point.y < GetPanelHeaderHeight() ? 0 : 1;
		for (u32 button : {Button_Layers, Button_Options, Button_Help})
		{
			auto rect = GetSummaryButtonRect(button);
			if (point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom) result.buttonSelected = button;
		}
		HitTestStatusLinks(result, point);
		if (point.y >= m_clientHeight - GetTimelineHeight())
		{
			result.section = 3;
			result.timelineSelected = float((double(point.x) - transform.offset) / transform.pixelsPerSecond);
			return;
		}
		if (point.y < GetPanelHeaderHeight()) return;
		for (auto row : m_panelOrder)
		{
			if (!row->seen || float(point.y) < row->y || float(point.y) >= row->y + row->height) continue;
			double left = transform.ToX(row->start);
			double right = transform.ToX(GetPlayTime());
			if (point.x >= left && point.x <= right) { result.processSelected = true; result.processLocation = row->location; }
			break;
		}
	}

	void Visualizer::PaintActiveWorkView(PaintContext& context)
	{
		m_errorCountRect = {};
		m_progressRectLeft = 16;
		if (m_panelLayoutHeight != m_clientHeight || m_panelLayoutWidth != m_clientWidth || m_panelLayoutHeader != GetPanelHeaderHeight() || m_panelLayoutMaxHeight != m_config.maxActiveProcessHeight)
			SyncActiveWorkView(GetTime(), m_panelLayoutHeight >= 0);
		const int header = GetPanelHeaderHeight();
		const int primary = m_defaultFont.height + 16;
		context.SetFont(m_defaultFont);
		context.FillRect({0, 0, m_clientWidth, header}, m_headerBrush);
		StringBuffer<> value;
		u32 total = m_traceView.progressProcessesTotal, done = GetVisibleProgressDone(), errors = GetVisibleErrorCount();
		bool cancelled = m_traceView.finished && !errors && IsBuildCancelled();
		if (total) value.Appendf(TC("%u / %u"), done, total);
		else value.Append(m_trace.m_activeProcesses.empty() ? TCV("Waiting for work") : TCV("Work in progress"));
		int x = 10, right = GetTraceControlsRect().left - 10;
		int width = int(context.GetTextSize(value).cx) + 12;
		RECT badge{x, 4, Min(x + width, right), primary - 6};
		context.FillRect(badge, errors ? m_summaryErrorBrush : cancelled ? m_summaryNeutralBrush : m_summaryHealthyBrush);
		context.SetTextColor(m_textColor);
		context.Text(x + 6, 6, value, &badge);
		x += width + 14;
		int preferredInfoWidth = 0;
		if (GetSummaryAlertState())
		{
			preferredInfoWidth = int(context.GetTextSize(value.Clear().Appendf(TC("%u errors"), errors)).cx) + 14;
			if (total) preferredInfoWidth += int(context.GetTextSize(value.Clear().Appendf(TC("%u left"), total - Min(total, done))).cx) + 14;
			int minimumInfoWidth = errors ? int(context.GetTextSize(value.Clear().Appendf(TC("%u errors"), errors)).cx) : 0;
			right = PaintSummaryAlert(context, x, preferredInfoWidth, right, 4, primary - 6, minimumInfoWidth);
		}
		auto field = [&](StringView text, COLORREF color)
		{
			int fieldWidth = int(context.GetTextSize(text).cx);
			if (x + fieldWidth > right) return;
			context.SetTextColor(color);
			context.Text(x, 6, text, nullptr); x += fieldWidth + 14;
		};
		int essentialWidth = int(context.GetTextSize(value.Clear().Appendf(TC("%u errors"), errors)).cx) + 14;
		if (total) essentialWidth += int(context.GetTextSize(value.Clear().Appendf(TC("%u left"), total - Min(total, done))).cx) + 14;
		bool errorsFirst = errors && x + essentialWidth > right;
		auto errorField = [&]() {
			int left = x;
			field(value.Clear().Appendf(TC("%u errors"), errors), errors ? m_textErrorColor : m_mutedColor);
			if (errors && x > left) m_errorCountRect = {left, 6, x - 14, 6 + context.GetFont().height + 2};
		};
		if (errorsFirst) errorField();
		if (total) field(value.Clear().Appendf(TC("%u left"), total - Min(total, done)), m_mutedColor);
		if (!errorsFirst) errorField();
		if (m_traceView.GetCacheStatus(value.Clear())) field(value, m_mutedColor);
		u32 activeWorkCount = 0;
		for (auto row : m_panelOrder) if (row->seen) ++activeWorkCount;
		field(value.Clear().Appendf(TC("%u active"), activeWorkCount), m_mutedColor);
		if (!m_traceView.sessions.empty())
		{
			auto& host = m_traceView.sessions[0];
			if (host.memTotal && !host.memAvail.empty()) field(value.Clear().Appendf(TC("Mem %u%%"), u32(100ull * (host.memTotal - Min(host.memTotal, host.memAvail.back())) / host.memTotal)), m_mutedColor);
		}
		if (total) context.FillRect({0, primary - 2, int(u64(m_clientWidth) * Min(total, done) / total), primary}, errors ? m_processBrushes[0].error : cancelled ? m_summaryNeutralBrush : m_processBrushes[0].success);
		PaintSummaryButtons(context);
		int y = primary + PanelStatusTopPadding;
		m_statusLinks.clear();
		if (!m_traceView.title.empty())
		{
			RECT line{10, y, m_clientWidth - 10, y + m_defaultFont.height + 3};
			context.SetTextColor(m_textColor); context.Text(10, y, m_traceView.title, &line);
			y = line.bottom;
		}
		auto horde = m_traceView.statusMap.find((10ull << 32) | 6);
		if (horde != m_traceView.statusMap.end() && !horde->second.text.empty())
		{
			value.Clear().Append(TCV("Horde  ")).Append(horde->second.text);
			RECT line{10, y, m_clientWidth - 10, y + m_defaultFont.height + 3};
			context.SetTextColor(m_mutedColor);
			bool linkHovered = false;
			if (!horde->second.link.empty())
			{
				RECT link = line;
				link.right = Min(int(line.right), 10 + int(context.GetTextSize(value).cx));
				if ((linkHovered = BeginStatusLink(context, link, horde->second.link)))
					context.SetFont(m_defaultFont, true);
			}
			context.Text(10, y, value, &line);
			if (linkHovered)
				context.SetFont(m_defaultFont);
		}
		RECT body{16, header, m_clientWidth, Max(header, m_clientHeight - GetTimelineHeight())};
		PaintPanelWatermark(context, body);
		context.PushClip(body);
		context.SetSmoothGeometry(true);
		context.SetSmoothText(true);
		context.SetFont(m_panelFont);
		u64 playTime = GetPlayTime();
		const auto transform = GetPanelTimeTransform(playTime);
		for (auto row : m_panelOrder)
		{
			if (row->opacity <= 0 || row->height <= 0 || row->y >= float(body.bottom)) continue;
			auto& process = m_traceView.GetProcess(row->location);
			u64 stop = row->seen ? playTime : (process.stop == ~u64(0) ? playTime : process.stop);
			double left = transform.ToX(row->start);
			double end = transform.ToX(stop);
			if (end <= body.left || left >= body.right) continue;
			bool selected = !m_contextMenuOpen && m_processSelected && m_processSelectedLocation == row->location;
			context.FillRectF(float(Max(left, double(body.left))), row->y, float(Min(Max(left + 1, end), double(body.right))), row->y + row->height, m_processBrushes[selected].inProgress, row->opacity);
			float labelAlpha = row->labelOpacity * row->opacity;
			if (labelAlpha > 0.01f && row->height >= float(m_panelSmallFont.height - 1) && end - left > 8)
			{
				context.SetFont(row->height >= float(m_panelFont.height) ? m_panelFont : m_panelSmallFont);
				context.SetTextColor(selected ? m_textColor : m_processTextColor);
				context.SetTextOpacity(labelAlpha);
				context.TextInBarF(float(Max(left + 3, double(body.left + 3))), float(left), row->y, float(end), row->y + row->height, row->label, &body);
			}
		}
		context.SetTextOpacity(1.0f);
		context.SetSmoothText(false);
		context.SetSmoothGeometry(false);
		context.PopClip();
		context.SetFont(m_defaultFont); context.SetTextColor(m_mutedColor);
		m_contentHeight = m_clientHeight;
		m_contentWidth = int(transform.ToX(playTime) - double(m_scrollPosX));
		PaintPanelTimeline(context, transform, playTime);
		SchedulePanelAnimation(m_panelAnimationActive);
	}
}
