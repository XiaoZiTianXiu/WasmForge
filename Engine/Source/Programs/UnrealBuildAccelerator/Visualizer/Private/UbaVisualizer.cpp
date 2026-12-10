// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaVisualizer.h"
#include "UbaLogger.h"
#include <algorithm>
#include <string>

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	u64 ConvertTime(const TraceView& view, u64 time);

	#if !PLATFORM_WINDOWS
	void OffsetRect(RECT* r, int x, int y) { r->left += x; r->right += x; r->top += y; r->bottom += y; }
	#endif

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct Visualizer::DrawTextLogger : public Logger
	{
		DrawTextLogger(PaintContext& c, int fh, BrushHandle bb, int* scroll = nullptr, bool pinned = false, const POINT* anchor = nullptr)
			:	context(c)
			,	fontHeight(fh)
			,	backgroundBrush(bb)
		{
			textColor = context.GetTextColor();
			scrollOffset = scroll;
			isPinned = pinned;
			pinnedAnchor = anchor;
		}

		virtual void BeginScope() override {}
		virtual void EndScope() override {}
		virtual void Log(LogEntryType type, const tchar* str, u32 strLen) override
		{
			u32 textWidth = context.GetTextSize(StringView(str, strLen)).cx;

			lines.emplace_back(TString(str, strLen), textOffset, height, textColor);
			width = Max(width, int(textWidth + textOffset));
			height += fontHeight;
		}

		void AddSpace(int space = 5)
		{
			height += space;
		}

		void AddTextOffset(int offset)
		{
			textOffset += offset;
		}

		void AddWidth(int extra)
		{
			extraWidth += extra;
		}

		void DrawAtPos(int x, int y, bool hoverPlacement = false)
		{
			if (hoverPlacement && !isPinned) y = Max(6, y);
			RECT r;
			r.left = x;
			r.top = y;
			r.right = r.left + width;
			r.bottom = r.top + height;

			SIZE clientSize = context.GetClientSize();

			if (r.right > clientSize.cx)
			{
				OffsetRect(&r, -width - 15, 0);
				if (r.left < 0)
					OffsetRect(&r, -r.left, 0);
			}
			if ((!hoverPlacement || isPinned) && r.bottom > clientSize.cy)
			{
				OffsetRect(&r, 0, clientSize.cy - r.bottom);
				if (r.top < 0)
					OffsetRect(&r, 0, -r.top);
			}

			int visibleHeight = Min(height, Max(fontHeight * 3, int(clientSize.cy) - 30));
			if (hoverPlacement && !isPinned)
			{
				int available = int(clientSize.cy) - y - 6;
				if (height > Min(visibleHeight, available)) available -= fontHeight + 2;
				if (available < Min(height, fontHeight)) return;
				visibleHeight = Min(visibleHeight, available);
			}
			int scroll = scrollOffset ? Min(Max(*scrollOffset, 0), Max(0, height - visibleHeight)) : 0;
			if (scrollOffset) *scrollOffset = scroll;
			r.top = hoverPlacement && !isPinned ? y : Max(6, Min(int(r.top), int(clientSize.cy) - visibleHeight - 18));
			r.bottom = r.top + visibleHeight;
			RECT fillRect = r;
			fillRect.right = Min(int(clientSize.cx), int(fillRect.right) + 4 + extraWidth);
			context.FillRect(fillRect, backgroundBrush);
			context.PushClip(fillRect);
			for (auto& line : lines)
			{
				RECT tr = r;
				tr.left += line.left;
				tr.top += line.top - scroll;
				if (tr.top + fontHeight < r.top || tr.top >= r.bottom)
					continue;
				context.SetTextColor(line.color);
				context.Text(tr.left, tr.top, line.str, &fillRect);
			}
			context.PopClip();
			if (height > visibleHeight || isPinned)
			{
				RECT footer{r.left, r.bottom, fillRect.right, r.bottom + fontHeight + 2};
				context.FillRect(footer, backgroundBrush);
				context.SetTextColor(textColor);
				context.Text(footer.left + 3, footer.top, isPinned ? TCV("Pinned | Wheel: scroll | Esc: close") : TCV("Right-click: Pin details to scroll"), &footer);
			}
		}

		void DrawAtCursor()
		{
			POINT p = pinnedAnchor ? *pinnedAnchor : context.GetCursorClientPos();
			p.x += 3;
			p.y += 16;
			DrawAtPos(p.x, p.y, true);
		}

		DrawTextLogger& SetColor(COLORREF c) { textColor = c; return *this; }

		const POINT* pinnedAnchor = nullptr;
		int* scrollOffset = nullptr;
		bool isPinned = false;
		int width = 0;
		int height = 0;
		int textOffset = 2;
		int extraWidth = 0;
		struct Line { TString str; int left; int top; COLORREF color; };
		Vector<Line> lines;

		PaintContext& context;
		int fontHeight;
		BrushHandle backgroundBrush;
		COLORREF textColor;
		bool isFirst = true;
		using Logger::Log;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	void Visualizer::DrawCenteredText(VisualizerBackend::PaintContext& context, const StringBuffer<>* rows, u32 rowCount, BrushHandle backgroundBrush)
	{
		SIZE clientSize = context.GetClientSize();
		for (u32 i=0; i!=rowCount; ++i)
		{ 
			SIZE textSize = context.GetTextSize(rows[i]);

			RECT rect = { 0, 0, 0, 0 };
			int top = (clientSize.cy - textSize.cy)/2 + i*20;
			rect.left = (clientSize.cx - textSize.cx)/2;
			rect.right = (clientSize.cx + textSize.cx)/2;
			rect.bottom = top + textSize.cy;
			rect.top = top;

			if (backgroundBrush)
			{
				RECT r = rect;
				r.left -= 4;
				r.right += 4;
				r.top -= 2;
				r.bottom += 2;
				context.FillRect(r, backgroundBrush);
			}
			context.Text(rect.left, rect.top, rows[i], nullptr);
		}
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	bool Visualizer::Stats::operator==(const Stats& o) const
	{
		if (memcmp(this, &o, offsetof(Stats, connectionCount)) != 0)
			return false;
		if (connectionCount != o.connectionCount)
			return false;
		if (drives.size() != o.drives.size())
			return false;
		for (auto i=drives.begin(), i2=o.drives.begin(); i!=drives.end(); ++i, ++i2)
		{
			if (i->first != i2->first)
				return false;
			const Drive& a = i->second;
			const Drive& b = i2->second;
			if (a.busyPercent != b.busyPercent || a.readPerSecond != b.readPerSecond || a.writePerSecond != b.writePerSecond)
				return false;
		}
		return true;
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

	Visualizer::Visualizer(VisualizerConfig& config, Logger& logger, VisualizerBackend& backend)
	:	m_logger(logger)
	,	m_config(config)
	,	m_trace(logger)
	,	m_backend(backend)
	{
		m_autoScaleHorizontalPreference = m_config.AutoScaleHorizontal;
		m_overviewScale = m_config.horizontalScaleValue;
	}

	void Visualizer::SetAutoScaleHorizontal(bool enabled, bool rememberPreference)
	{
		m_config.AutoScaleHorizontal = enabled;
		if (rememberPreference)
		{
			m_autoScaleHorizontalPreference = enabled;
			m_autoScaleHorizontalPreferenceDirty = true;
		}
	}

	bool Visualizer::SaveConfig()
	{
		// Auto-fit is suspended while the user manually zooms, but that is a
		// per-view navigation state. Save only the last explicit menu choice. If
		// this window did not change it, preserve a newer choice from another
		// visualizer sharing the same owner-specific settings file.
		if (!m_autoScaleHorizontalPreferenceDirty && !m_config.filename.empty())
		{
			VisualizerConfig stored(m_config.filename.c_str());
			if (stored.Load(m_logger))
				m_autoScaleHorizontalPreference = stored.AutoScaleHorizontal;
		}
		bool activeForCurrentView = m_config.AutoScaleHorizontal;
		m_config.AutoScaleHorizontal = m_config.parent && IsActiveWorkView() ? activeForCurrentView : m_autoScaleHorizontalPreference;
		bool result = m_config.Save(m_logger);
		m_config.AutoScaleHorizontal = activeForCurrentView;
		if (result)
			m_autoScaleHorizontalPreferenceDirty = false;
		return result;
	}

	void Visualizer::InitBrushes()
	{
		auto CreateBrush = [&](u8 r, u8 g, u8 b) { return m_backend.CreateSolidBrush(RGB(r, g, b)); };

		if (m_config.DarkMode)
		{
			m_textColor = RGB(244, 247, 250);
			m_mutedColor = RGB(175, 190, 206);
			m_processTextColor = RGB(230, 238, 233);
			m_textWarningColor = RGB(247, 193, 96);
			m_textErrorColor = RGB(255, 136, 142);

			m_processBrushes[0].inProgress = CreateBrush(47, 111, 130);
			m_processBrushes[1].inProgress = CreateBrush(50, 119, 138);
			m_processBrushes[0].inProgressRace = CreateBrush(75, 100, 143);
			m_processBrushes[1].inProgressRace = CreateBrush(93, 112, 157);

			m_processBrushes[0].error = CreateBrush(182, 62, 72);
			m_processBrushes[1].error = CreateBrush(190, 66, 79);

			m_processBrushes[0].returned = CreateBrush(85, 100, 117);
			m_processBrushes[1].returned = CreateBrush(100, 113, 130);

			// Keep the original brightness order: darker reads, execution, brighter writes.
			m_processBrushes[0].recv = CreateBrush(44, 94, 68);
			m_processBrushes[1].recv = CreateBrush(51, 103, 74);
			m_processBrushes[0].success = CreateBrush(48, 101, 73);
			m_processBrushes[1].success = CreateBrush(55, 110, 79);
			m_processBrushes[0].send = CreateBrush(53, 119, 83);
			m_processBrushes[1].send = CreateBrush(59, 125, 88);
			m_processBrushes[0].cacheFetchTest = CreateBrush(90, 96, 132);
			m_processBrushes[1].cacheFetchTest = CreateBrush(103, 111, 150);
			m_processBrushes[0].cacheFetchDownload = CreateBrush(113, 88, 129);
			m_processBrushes[1].cacheFetchDownload = CreateBrush(128, 102, 146);
			m_processBrushes[0].cacheMiss = CreateBrush(91, 102, 118);
			m_processBrushes[1].cacheMiss = CreateBrush(100, 113, 130);
			m_processBrushes[0].warning = CreateBrush(140, 99, 31);
			m_processBrushes[1].warning = CreateBrush(148, 105, 33);
			m_processBrushes[0].idle = CreateBrush(52, 63, 77);
			m_processBrushes[1].idle = CreateBrush(78, 93, 110);

			m_canvasColor = RGB(28, 33, 40);
			m_backgroundBrush = m_backend.CreateSolidBrush(m_canvasColor);
			m_separatorPen = m_backend.CreatePen(RGB(62, 75, 90));
			m_tooltipBackgroundBrush = CreateBrush(43, 51, 62);
			m_errorGroupBrush = CreateBrush(68, 45, 51);
			m_checkboxPen = m_backend.CreatePen(RGB(119, 139, 157));
			m_traceButtonBrush = CreateBrush(44, 57, 70);
			m_traceButtonSelectedBrush = CreateBrush(58, 78, 97);
			m_headerBrush = CreateBrush(36, 43, 52);
			m_sessionConnectedBrush[0] = CreateBrush(44, 55, 67);
			m_sessionConnectedBrush[1] = CreateBrush(52, 70, 85);
			m_sessionStatusBrush[0] = CreateBrush(113, 132, 151);
			m_sessionStatusBrush[1] = CreateBrush(69, 204, 139);
			m_summaryHealthyBrush = CreateBrush(45, 81, 60);
			m_summaryNeutralBrush = CreateBrush(54, 62, 71);
			m_summaryWarningBrush = CreateBrush(80, 61, 32);
			m_summaryErrorBrush = CreateBrush(87, 43, 53);

			m_sendColor = RGB(189, 137, 237); // Violet: send.
			m_recvColor = RGB(73, 187, 244); // Cyan-blue: receive.
			m_cpuColor = RGB(245, 209, 79); // Yellow: CPU (familiar UBA mapping).
			m_memColor = RGB(130, 217, 86); // Green: commit.
			m_memPhysicalColor = RGB(64, 196, 168); // Teal: physical.
			m_memPageFileColor = RGB(232, 128, 168); // Pink: page file.
			m_driveColor = RGB(240, 124, 124); // Coral: drive, distinct from memory.
			m_activeProcColor = RGB(209, 217, 227);
		}
		else
		{
			// Light mode is a complete palette, not dark UI overlays on a system gray.
			m_textColor = RGB(20, 34, 47);
			m_mutedColor = RGB(67, 83, 101);
			m_processTextColor = RGB(37, 54, 49);
			m_textWarningColor = RGB(131, 82, 12);
			m_textErrorColor = RGB(163, 36, 50);

			m_processBrushes[0].inProgress = CreateBrush(166, 216, 231);
			m_processBrushes[1].inProgress = CreateBrush(130, 197, 219);
			m_processBrushes[0].inProgressRace = CreateBrush(180, 205, 235);
			m_processBrushes[1].inProgressRace = CreateBrush(157, 187, 225);

			m_processBrushes[0].error = CreateBrush(249, 184, 186);
			m_processBrushes[1].error = CreateBrush(239, 157, 163);

			m_processBrushes[0].returned = CreateBrush(203, 215, 226);
			m_processBrushes[1].returned = CreateBrush(180, 196, 214);

			m_processBrushes[0].recv = CreateBrush(167, 213, 178);
			m_processBrushes[1].recv = CreateBrush(139, 199, 157);
			m_processBrushes[0].success = CreateBrush(171, 219, 183);
			m_processBrushes[1].success = CreateBrush(143, 205, 162);
			m_processBrushes[0].send = CreateBrush(201, 238, 211);
			m_processBrushes[1].send = CreateBrush(199, 232, 207);
			m_processBrushes[0].cacheFetchTest = CreateBrush(195, 202, 233);
			m_processBrushes[1].cacheFetchTest = CreateBrush(170, 181, 220);
			m_processBrushes[0].cacheFetchDownload = CreateBrush(216, 195, 231);
			m_processBrushes[1].cacheFetchDownload = CreateBrush(198, 170, 219);
			m_processBrushes[0].cacheMiss = CreateBrush(206, 216, 229);
			m_processBrushes[1].cacheMiss = CreateBrush(183, 198, 218);
			m_processBrushes[0].warning = CreateBrush(245, 218, 146);
			m_processBrushes[1].warning = CreateBrush(235, 201, 118);
			m_processBrushes[0].idle = CreateBrush(225, 232, 240);
			m_processBrushes[1].idle = CreateBrush(206, 218, 232);

			m_separatorPen = m_backend.CreatePen(RGB(181, 193, 206));
			m_canvasColor = RGB(245, 248, 251);
			m_backgroundBrush = m_backend.CreateSolidBrush(m_canvasColor);
			m_tooltipBackgroundBrush = CreateBrush(255, 255, 255);
			m_errorGroupBrush = CreateBrush(251, 235, 237);
			m_checkboxPen = m_backend.CreatePen(RGB(96, 119, 141));
			m_traceButtonBrush = CreateBrush(214, 225, 236);
			m_traceButtonSelectedBrush = CreateBrush(192, 212, 230);
			m_headerBrush = CreateBrush(231, 237, 243);
			m_sessionConnectedBrush[0] = CreateBrush(215, 230, 240);
			m_sessionConnectedBrush[1] = CreateBrush(195, 217, 232);
			m_sessionStatusBrush[0] = CreateBrush(92, 112, 133);
			m_sessionStatusBrush[1] = CreateBrush(23, 132, 82);
			m_summaryHealthyBrush = CreateBrush(211, 236, 222);
			m_summaryNeutralBrush = CreateBrush(220, 226, 232);
			m_summaryWarningBrush = CreateBrush(253, 236, 190);
			m_summaryErrorBrush = CreateBrush(251, 221, 224);

			// Match graph meanings across themes, using darker inks on the light canvas.
			m_sendColor = RGB(129, 58, 177);
			m_recvColor = RGB(0, 108, 168);
			m_cpuColor = RGB(145, 102, 0); // Darker yellow for contrast on the light canvas.
			m_memColor = RGB(37, 112, 44);
			m_memPhysicalColor = RGB(12, 110, 98);
			m_memPageFileColor = RGB(158, 40, 90);
			m_driveColor = RGB(192, 55, 69);
			m_activeProcColor = RGB(87, 100, 119);
		}

		m_cursorPen = m_backend.CreatePen(m_config.DarkMode ? RGB(145, 194, 216) : RGB(40, 112, 149));
		m_tracePinBrush = m_backend.CreateSolidBrush(m_config.DarkMode ? RGB(145, 194, 216) : RGB(40, 112, 149));
		m_tracePinIdlePen = m_backend.CreatePen(m_config.DarkMode ? RGB(77, 96, 112) : RGB(140, 157, 172));
		m_textPen = m_backend.CreatePen(m_textColor);
		m_sendPen = m_backend.CreatePen(m_sendColor);
		m_recvPen = m_backend.CreatePen(m_recvColor);
		m_cpuPen = m_backend.CreatePen(m_cpuColor);
		m_memPen = m_backend.CreatePen(m_memColor);
		m_memPhysicalPen = m_backend.CreatePen(m_memPhysicalColor);
		m_memPageFilePen = m_backend.CreatePen(m_memPageFileColor);
		m_drivePen = m_backend.CreatePen(m_driveColor);
		m_activeProcPen = m_backend.CreatePen(m_activeProcColor);

		m_coloredBrushes.clear(); // Needs to be recreated
	}

	u64 Visualizer::GetPlayTime(u64 now)
	{
		if (m_replay)
		{
			u64 time = m_replayPosition + (m_paused || now <= m_replayWallTime ? 0 : (now - m_replayWallTime) * m_replay);
			// Replay can catch up with a recording, but active bars must never run
			// ahead of its clock and then shrink when their stop events arrive.
			if (m_usingNamed && m_fileName.IsEmpty() && m_traceView.realStartTime && !m_traceView.finished)
				time = Min(time, now > m_traceView.realStartTime ? now - m_traceView.realStartTime : 0);
			return time;
		}
		return m_traceView.startTime && now > m_traceView.startTime ? now - m_traceView.startTime : 0;
	}

	void Visualizer::SetReplayPosition(u64 time, u64 now)
	{
		m_replayPosition = time;
		m_replayWallTime = now;
	}

	void Visualizer::SetReplaySpeed(u32 speed, u64 now)
	{
		if (m_traceView.finished) return;
		m_holdTraceForReplay = true;
		// Only future elapsed time uses the new rate. Zero is live mode, not pause.
		SetReplayPosition(GetPlayTime(now), now);
		m_replay = Max(1u, speed);
	}

	void Visualizer::SetPlaybackPaused(bool paused, u64 now)
	{
		if (m_paused == paused || m_traceView.finished) return;
		m_holdTraceForReplay = true;
		SetReplayPosition(GetPlayTime(now), now);
		m_replay = Max(1u, m_replay);
		m_paused = paused;
		SchedulePanelAnimation(m_panelAnimationActive);
	}

	bool Visualizer::Seek(u64 time)
	{
		if (m_client || (m_fileName.IsEmpty() && !m_usingNamed)) return false;
		auto* tab = FindTraceTab(m_currentTraceKey);
		auto retained = tab ? tab->retained : nullptr;
		u64 now = GetTime();
		bool resumeLive = m_fileName.IsEmpty() && !m_traceView.finished && m_traceView.realStartTime
			&& (!tab || !tab->finished)
			&& (!retained || retained->live)
			&& time >= (now > m_traceView.realStartTime ? now - m_traceView.realStartTime : 0);
		m_holdTraceForReplay = !resumeLive;
		Reset();
		if (retained)
		{
			if (!m_trace.StartReadRetained(m_traceView, retained, !resumeLive)) return false;
		}
		else if (!m_fileName.IsEmpty())
		{
			if (!m_trace.ReadFile(m_traceView, m_fileName.data, true)) return false;
		}
		else
		{
			if (!m_trace.StartReadNamed(m_traceView, nullptr, true, !resumeLive)) return false;
			now = GetTime();
			time = Min(time, now > m_traceView.realStartTime ? now - m_traceView.realStartTime : 0);
		}
		if (resumeLive)
		{
			// Reopening without replay restores the producer clock and exit monitoring.
			m_replay = 0;
			m_paused = false;
			m_autoScroll = true;
			AutoShowFirstError();
			return true;
		}
		bool changed = false;
		bool ok = !m_fileName.IsEmpty() ? m_trace.UpdateReadFile(m_traceView, time, changed) : m_trace.UpdateReadNamed(m_traceView, time, changed);
		m_replay = Max(1u, m_replay);
		SetReplayPosition(time); // Parsing/IO time is not part of the replay clock.
		m_autoScroll = !m_paused;
		AutoShowFirstError();
		return ok;
	}

	struct SessionRec
	{
		TraceView::Session* session;
		u32 index;
	};
	void Populate(SessionRec* recs, TraceView& traceView, bool sort)
	{
		u32 count = u32(traceView.sessions.size());
		for (u32 i = 0, e = count; i != e; ++i)
			recs[i] = { &traceView.sessions[i], i };
		if (count <= 1 || !sort)
			return;
		std::sort(recs + 1, recs + traceView.sessions.size(), [](SessionRec& a, SessionRec& b)
			{
				auto& as = *a.session;
				auto& bs = *b.session;
				if ((as.processActiveCount != 0) != (bs.processActiveCount != 0))
					return as.processActiveCount > bs.processActiveCount;
				if (as.processActiveCount && as.proxyCreated != bs.proxyCreated)
					return int(as.proxyCreated) > int(bs.proxyCreated);
				return a.index < b.index;
			});
	}

	int Visualizer::GetTimelineHeight()
	{
		return m_timelineFont.height + 8;
	}

	int Visualizer::GetTimelineTop()
	{
		int timelineHeight = GetTimelineHeight();
		int posY = m_contentHeight - timelineHeight;
		int maxY = int(m_clientHeight - timelineHeight);
		return m_config.LockTimelineToBottom ? maxY : Min(posY, maxY);
	}

	bool Visualizer::ActiveProcessesShouldFillHeight() const
	{
		return IsActiveWorkView();
	}

	StringBufferBase& Visualizer::GetTitlePrefix(StringBufferBase& out)
	{
		out.Clear();
		out.Append(TC("UbaVisualizer"));
		#if UBA_DEBUG
		out.Appendf(TC(" (DEBUG, %s)"), m_backend.GetName());
		#endif
		out.Append(TC(" - "));
		return out;
	}

	StringBuffer<128> Visualizer::GetWorldTime(u64 time)
	{
		return GetWorldTime(TimeToS(time));
	}

	StringBuffer<128> Visualizer::GetWorldTime(float seconds)
	{
		return StringBuffer<128>(DateToText(double(m_traceView.traceSystemStartTimeUs) / 1'000'000.0 + double(seconds)).str);
	}

	const Vector<TString>& Visualizer::GetFilterTerms() const
	{
		if (m_filterTermsString == m_filterString) return m_filterTerms;
		m_filterTermsString = m_filterString;
		m_filterTerms.clear();
		for (size_t start = 0; start < m_filterString.size();)
		{
			while (start < m_filterString.size() && (m_filterString[start] == ' ' || m_filterString[start] == '\t')) ++start;
			if (start == m_filterString.size()) break;
			size_t end = start;
			while (end < m_filterString.size() && m_filterString[end] != ' ' && m_filterString[end] != '\t') ++end;
			m_filterTerms.emplace_back(m_filterString.substr(start, end - start));
			start = end;
		}
		return m_filterTerms;
	}

	bool Visualizer::MatchesFilter(const TraceView::Process& process) const
	{
		for (const auto& term : GetFilterTerms())
			if (!Contains(process.description.c_str(), term.c_str()) && !Contains(process.breadcrumbs.c_str(), term.c_str()))
				return false;
		return true;
	}

	bool Visualizer::MatchesFilter(const TraceView::WorkRecord& work) const
	{
		for (const auto& term : GetFilterTerms())
		{
			bool found = work.description && Contains(work.description, term.c_str());
			if (!found)
				for (const auto& entry : work.entries)
					if (entry.text && Contains(entry.text, term.c_str())) { found = true; break; }
			if (!found) return false;
		}
		return true;
	}

	bool Visualizer::IsFilterCompactView() const
	{
		return m_config.FilterCompactView && !m_filterString.empty() && !IsActiveWorkView();
	}

	u32 Visualizer::GetSessionFilterMatchCount(u32 sessionIndex) const
	{
		u32 count = 0;
		for (const auto& processor : m_traceView.sessions[sessionIndex].processors)
			for (const auto& process : processor.processes)
				count += MatchesFilter(process) ? 1 : 0;
		if (sessionIndex == 0 && m_config.showWorkers)
			for (const auto& track : m_traceView.workTracks)
				for (const auto& work : track.records)
					count += work.start != work.stop && MatchesFilter(work) ? 1 : 0;
		return count;
	}

	int Visualizer::PaintSessionFilterCount(PaintContext& context, u32 sessionIndex, int top, int right)
	{
		if (m_filterString.empty()) return right;
		u32 count = GetSessionFilterMatchCount(sessionIndex);
		StringBuffer<64> label;
		label.Appendf(TC("%u %s"), count, count == 1 ? TC("match") : TC("matches"));
		context.SetFont(m_defaultFont);
		int width = Max(int(context.GetTextSize(label).cx), int(context.GetTextSize(TCV("0 matches")).cx)) + 16;
		RECT badge{Max(0, right - width), top + 2, right, top + m_sessionStepY - 2};
		context.FillRect(badge, count ? m_summaryHealthyBrush : m_traceButtonBrush);
		context.SetTextColor(count ? m_textColor : m_mutedColor);
		context.TextInBar(badge.left + 8, badge, label, &badge);
		return badge.left - 8;
	}

	void Visualizer::PaintFilterPanel(PaintContext& context, u32 visibleBoxes)
	{
		const int padding = 16;
		const int rowHeight = m_defaultFont.height + 8;
		const int queryHeight = m_summaryFont.height + 16;
		context.SetFont(m_summaryFont);
		int queryWidth = context.GetTextSize(ToView(m_filterString)).cx;
		int width = Min(Max(340, queryWidth + padding * 2 + 24), Min(560, m_clientWidth - 24));
		int height = padding * 2 + rowHeight * 2 + queryHeight + 12;
		int left = (m_clientWidth - width) / 2;
		int top = Max(8, (m_clientHeight - height) / 2);
		m_filterPanelRect = {left, top, left + width, top + height};
		// One translucent surface keeps the timeline visible without sacrificing text contrast.
		context.FillRectF(float(left), float(top), float(left + width), float(top + height), m_tooltipBackgroundBrush, .88f);
		context.SetPen(m_separatorPen);
		context.Rectangle(left, top, left + width, top + height);
		int contentLeft = left + padding, contentRight = left + width - padding;
		int y = top + padding;
		context.SetFont(m_defaultFont);
		context.SetTextColor(m_mutedColor);
		context.Text(contentLeft, y, TCV("FILTER"), nullptr);
		StringBuffer<64> count;
		count.Appendf(TC("%u visible"), visibleBoxes);
		int countWidth = context.GetTextSize(count).cx;
		context.Text(contentRight - countWidth, y, count, nullptr);

		y += rowHeight + 4;
		RECT query{contentLeft, y, contentRight, y + queryHeight};
		context.FillRectF(float(query.left), float(query.top), float(query.right), float(query.bottom), m_backgroundBrush, .55f);
		context.SetPen(m_checkboxPen);
		// Small magnifier drawn with native geometry, independent of icon fonts.
		int cx = contentLeft + 13, cy = y + queryHeight / 2 - 2;
		POINT ring[] = {{cx-3,cy-5},{cx+3,cy-5},{cx+5,cy-3},{cx+5,cy+3},{cx+3,cy+5},{cx-3,cy+5},{cx-5,cy+3},{cx-5,cy-3},{cx-3,cy-5}};
		for (u32 i = 1; i < sizeof_array(ring); ++i) context.Line(ring[i-1].x, ring[i-1].y, ring[i].x, ring[i].y);
		context.Line(cx + 4, cy + 4, cx + 8, cy + 8);
		context.SetFont(m_summaryFont);
		context.SetTextColor(m_textColor);
		query.left += 30; query.right -= 8;
		// Keep the newly typed end visible for long filters.
		context.TextInBar(Min(int(query.left), int(query.right) - queryWidth), query, ToView(m_filterString), &query);

		y += queryHeight + 12;
		context.SetFont(m_defaultFont);
		int side = Max(12, m_defaultFont.height);
		int labelWidth = context.GetTextSize(TCV("Compact view")).cx;
		m_filterCompactRect = {contentLeft - 4, y - 4, contentLeft + side + 8 + labelWidth + 4, y + rowHeight};
		if (m_buttonSelected == Button_FilterCompact)
			context.FillRectF(float(m_filterCompactRect.left), float(m_filterCompactRect.top), float(m_filterCompactRect.right), float(m_filterCompactRect.bottom), m_traceButtonSelectedBrush, .65f);
		context.SetPen(m_config.FilterCompactView ? m_textPen : m_checkboxPen);
		if (m_config.FilterCompactView) context.FillRect({contentLeft, y, contentLeft + side, y + side}, m_summaryHealthyBrush);
		context.Rectangle(contentLeft, y, contentLeft + side, y + side);
		if (m_config.FilterCompactView)
		{
			context.Line(contentLeft + 3, y + side / 2, contentLeft + side / 2, y + side - 3);
			context.Line(contentLeft + side / 2, y + side - 3, contentLeft + side - 3, y + 3);
		}
		context.SetTextColor(m_textColor);
		context.Text(contentLeft + side + 8, y, TCV("Compact view"), nullptr);
		context.SetTextColor(m_mutedColor);
		int hintWidth = context.GetTextSize(TCV("Esc clears")).cx;
		if (contentRight - hintWidth > m_filterCompactRect.right + 12)
			context.Text(contentRight - hintWidth, y, TCV("Esc clears"), nullptr);
		context.SetTextColor(m_textColor);
	}

	void Visualizer::FilterChanged()
	{
		Unselect();
		m_filterCompactRect = {};
		m_filterPanelRect = {};
		if (m_config.FilterCompactView)
		{
			m_scrollPosY = 0;
			RecalculateLayout();
		}
		Redraw(true);
	}

	void Visualizer::ToggleFilterCompactView()
	{
		m_config.FilterCompactView = !m_config.FilterCompactView;
		m_scrollPosY = 0;
		Unselect();
		RecalculateLayout();
		Redraw(true);
	}

	void Visualizer::HitTest(HitTestResult& outResult, PaintContext& context, const POINT& pos)
	{
		const bool compactFilter = IsFilterCompactView();
		if (!m_filterString.empty() && pos.x >= m_filterCompactRect.left && pos.x < m_filterCompactRect.right && pos.y >= m_filterCompactRect.top && pos.y < m_filterCompactRect.bottom)
		{
			outResult.buttonSelected = Button_FilterCompact;
			return;
		}
		if (!m_filterString.empty() && pos.x >= m_filterPanelRect.left && pos.x < m_filterPanelRect.right && pos.y >= m_filterPanelRect.top && pos.y < m_filterPanelRect.bottom)
			return;
		if (HitTestTraceControls(outResult, pos)) return;
		if (IsCompactView() || IsActiveWorkView() || m_traceView.sessions.empty())
			for (u32 button : {Button_Layers, Button_Options, Button_Help})
			{
				auto r = GetSummaryButtonRect(button);
				if (pos.x >= r.left && pos.x < r.right && pos.y >= r.top && pos.y < r.bottom)
				{
					outResult.buttonSelected = button; outResult.section = 0; return;
				}
			}
		if (m_traceView.sessions.empty()) { outResult.section = 0; return; }
		if ((IsCompactView() || IsActiveWorkView()) && GetVisibleErrorCount() && pos.x >= m_errorCountRect.left && pos.x < m_errorCountRect.right && pos.y >= m_errorCountRect.top && pos.y < m_errorCountRect.bottom)
		{
			outResult.errorsSelected = true; outResult.section = 0;
			return;
		}
		const int GraphHeight = GetGraphHeight();
		if (IsActiveWorkView()) { HitTestActiveWorkView(outResult, pos); return; }
		UpdateLaneGutter();
		u64 playTime = GetPlayTime();

		context.SetFont(m_defaultFont);

		int posY = int(m_scrollPosY) + (IsCompactView() ? GetSummaryHeight() : 0);
		int boxHeight = m_config.boxHeight;
		int processStepY = boxHeight + 1;
		float scaleX = 50.0f*m_zoomValue*m_config.horizontalScaleValue;

		RECT progressRect = { 0, 0, m_clientWidth, m_clientHeight };
		progressRect.left += m_progressRectLeft;
		progressRect.bottom = m_config.showTimeline ? GetTimelineTop() : m_clientHeight;
		if (IsCompactView())
			progressRect.top = GetSummaryHeight();

		if (IsCompactView() && pos.y >= 0 && pos.y < GetSummaryHeight())
		{
			outResult.section = 0;
			for (u32 button : {Button_Options, Button_Layers, Button_Help})
			{
				RECT r = GetSummaryButtonRect(button);
				if (pos.x >= r.left && pos.x < r.right && pos.y >= r.top && pos.y < r.bottom)
					outResult.buttonSelected = button;
			}
			HitTestStatusLinks(outResult, pos);
			return;
		}

		if (!IsCompactView())
		{
			int boxSide = 8;
			int boxStride = boxSide + 2;
			int top = 5;
			int bottom = top + boxSide;
			int left = progressRect.right - 7 - boxSide;
			int right = progressRect.right - 7;
			for (int i = VisualizerFlag_Count - 1; i >= 0; --i)
			{
				if (pos.x >= left && pos.x <= right && pos.y >= top && pos.y <= bottom)
				{
					outResult.buttonSelected = i;
					return;
				}
				left -= boxStride;
				right -= boxStride;
			}
		}

		outResult.section = 0;

		if (m_config.showTimeline && !m_traceView.sessions.empty())
		{
			int timelineTop = GetTimelineTop();
			if (pos.y >= timelineTop)// && pos.y < timelineTop + 40)
			{
				outResult.section = 3;
				float timeScale = (m_config.horizontalScaleValue * m_zoomValue)*50.0f;
				float startOffset = -(m_scrollPosX / timeScale);
				outResult.timelineSelected = startOffset + float(pos.x - m_progressRectLeft) / timeScale;
				return;
			}
		}

		u64 lastStop = 0;

		Font& activeFont = context.GetFont();

		if (!IsCompactView() && m_config.showStatus && !m_traceView.title.empty())
			posY += activeFont.height + 2;

		if (!IsCompactView() && m_config.showProgress && m_traceView.progressProcessesTotal)
			posY += activeFont.height + 2;

		if (!IsCompactView() && m_config.showStatus && !m_traceView.statusMap.empty())
		{
			HitTestStatusLinks(outResult, pos);
			if (!outResult.hyperLink.empty())
				return;

			u32 lastRow = ~0u;
			u32 row = ~0u;
			for (auto& kv : m_traceView.statusMap)
			{
				if (kv.second.text.empty())
					continue;

				row = u32(kv.first >> 32);
				if (lastRow != ~0u && lastRow != row)
					posY += activeFont.height + 2;
				lastRow = row;
			}
			if (row != ~0u)
				posY += activeFont.height + 2;
			posY += 3;
		}

		if (pos.y >= posY)
			outResult.section = 1;

		if (!compactFilter && m_config.showActiveProcessGraph)
		{
			if (pos.y > posY && pos.y < posY + GraphHeight)
			{
				float timeScale = (m_config.horizontalScaleValue * m_zoomValue)*50.0f;
				float startOffset = -(m_scrollPosX / timeScale);
				u64 selectedTimeMs = u64(1000.0f*(startOffset + float(pos.x - m_progressRectLeft) / timeScale));

				u64 lastTime = m_traceView.activeProcessCounts.empty() ? 0 : m_traceView.activeProcessCounts[m_traceView.activeProcessCounts.size()-1].time;
				if (selectedTimeMs < TimeToMs(lastTime))
				{
					u16 count = 0;
					for (auto& entry : m_traceView.activeProcessCounts)
					{
						count = entry.count;
						if (TimeToMs(entry.time) > selectedTimeMs)
							break;
					}

					outResult.activeProcessGraphSelected = true;
					outResult.activeProcessCount = count;
				}
			}
			posY += GraphHeight;
		}

		TraceView::ProcessLocation& outLocation = outResult.processLocation;

		if (!compactFilter && m_config.showActiveProcesses && !m_trace.m_activeProcesses.empty())
		{
			PaintActiveProcesses(context, posY, [&](TraceView::ProcessLocation& processLocation, u32 boxHeight, bool firstWithHeight)
				{
					if (pos.y < posY || pos.y > posY + int(boxHeight))
						return;
					auto& session = m_trace.GetSession(m_traceView, processLocation.sessionIndex);
					TraceView::Process& process = session.processors[processLocation.processorIndex].processes[processLocation.processIndex];

					int posX = int(m_scrollPosX) + progressRect.left;
					u64 stop = process.stop;
					bool done = stop != ~u64(0);
					if (!done)
						stop = playTime;
					int left = posX + int(float(TimeToS(process.start)) * scaleX);
					int right = posX + int(float(TimeToS(stop)) * scaleX) - 1;

					if (pos.x >= left && pos.x <= right)
					{
						outLocation.sessionIndex = processLocation.sessionIndex;
						outLocation.processorIndex = processLocation.processorIndex;
						outLocation.processIndex = processLocation.processIndex;
						outResult.processSelected = true;
						return;
					}
				});
			if (outResult.processSelected)
				return;
		}

		if (pos.y >= posY)
			outResult.section = 2;

		Vector<SessionRec> sortedSessions;
		sortedSessions.resize(m_traceView.sessions.size());

		Populate(sortedSessions.data(), m_traceView, m_config.SortActiveRemoteSessions);

		for (u64 sessionIt = 0, sessionEnd = m_traceView.sessions.size(); sessionIt != sessionEnd; ++sessionIt)
		{
			bool isFirst = sessionIt == 0;
			auto& session = *sortedSessions[sessionIt].session;
			bool hasUpdates = !session.updates.empty();
			if (!isFirst)
			{
				if (!hasUpdates && session.processors.empty())
					continue;
				if (!compactFilter && !m_config.showFinishedProcesses && session.disconnectTime != ~u64(0))
					continue;
			}

			u32 sessionIndex = sortedSessions[sessionIt].index;
			if (!compactFilter && !isFirst)
				posY += 3;

			if (!compactFilter && m_config.showTitleBars)
			{
				if (pos.y >= posY && pos.y < posY + m_sessionStepY)
				{
					RECT info = GetSessionInfoRect(posY);
					bool overInfo = pos.x >= info.left && pos.x < info.right && pos.y >= info.top && pos.y < info.bottom;
					RECT link = GetSessionLinkRect(sessionIndex, posY);
					StringView url = GetSessionLink(sessionIndex);
					bool overLink = url.count && pos.x >= link.left && pos.x < link.right && pos.y >= link.top && pos.y < link.bottom;
					if (pos.x >= 0 && pos.x < m_clientWidth)
					{
						outResult.sessionSelectedIndex = sessionIndex;
						outResult.section = 0; // Ctrl-scroll titles changes UI text, not process height.
						outResult.sessionCollapseSelected = !overInfo && !overLink;
						outResult.sessionInfoSelected = overInfo;
						if (overLink) outResult.hyperLink.assign(url.data, url.count);
						return;
					}
				}

				posY += m_sessionStepY;
			}

			if (!compactFilter && IsSessionCollapsed(sessionIndex))
			{
				for (auto& processor : session.processors)
					if (!processor.processes.empty())
						lastStop = Max(lastStop, processor.processes.back().stop);
				continue;
			}

			bool showGraph = !compactFilter && (m_config.showNetworkStats || m_config.showCpuMemStats || m_config.showDriveStats);
			if (showGraph && !session.updates.empty())
			{
				if (pos.y >= posY && pos.y < posY + GraphHeight) outResult.section = 4;
				int posX = int(m_scrollPosX) + progressRect.left;

				if (pos.y >= posY && pos.y < posY + GraphHeight && pos.x >= posX)
				{
					bool loop = true;
					u32 reconnectIndex = 0;
					u64 sampleCount = Min(session.updates.size(), Min(Min(session.networkSend.size(), session.networkRecv.size()), Min(Min(session.ping.size(), session.memAvail.size()), Min(Min(session.memPhysicalAvail.size(), session.memPageFileInUse.size()), Min(session.cpuLoad.size(), session.connectionCount.size())))));
					while (loop)
					{
						u64 i = 0;
						u64 e = 0;

						if (reconnectIndex)
							i = session.reconnectIndices[reconnectIndex - 1];

						if (reconnectIndex < session.reconnectIndices.size())
							e = Min(u64(session.reconnectIndices[reconnectIndex]), sampleCount);
						else
						{
							e = sampleCount;
							loop = false;
						}

						int prevX = -1;
						int prevCenterX = -1;
						for (; i!=e; ++i)
						{
							u64 updateTime = session.updates[i];
							auto updateSend = session.networkSend[i];
							auto updateRecv = session.networkRecv[i];

							int x = posX + int(float(TimeToS(updateTime)) * scaleX);
							int centerX = prevX != -1 ? (prevX + (x - prevX)/2) : x;

							if (prevCenterX != -1 && pos.x >= prevCenterX && pos.x < centerX)
							{
								u64 prevTime = 0;
								u64 prevSend = 0;
								u64 prevRecv = 0;
								if (i > 0)
								{
									prevTime = session.updates[i - 1];
									prevSend = Min(session.networkSend[i - 1], updateSend);
									prevRecv = Min(session.networkRecv[i - 1], updateRecv);
								}

								double duration = TimeToS(updateTime - prevTime);
								outResult.stats.recvBytes = updateRecv;
								outResult.stats.sendBytes = updateSend;
								outResult.stats.recvBytesPerSecond = u64(float(updateRecv - prevRecv) / duration);
								outResult.stats.sendBytesPerSecond = u64(float(updateSend - prevSend) / duration);
								outResult.stats.ping = session.ping[i];
								outResult.stats.memAvail = session.memAvail[i];
								outResult.stats.cpuLoad = session.cpuLoad[i];
								outResult.stats.memTotal = session.memTotal;
								outResult.stats.memPhysicalAvail = session.memPhysicalAvail[i];
								outResult.stats.memPhysicalTotal = session.memPhysicalTotal;
								outResult.stats.memPageFileInUse = session.memPageFileInUse[i];
								outResult.stats.memPageFileTotal = session.memPageFileTotal;
								outResult.stats.connectionCount = session.connectionCount[i];
								outResult.statsSelected = true;
								outResult.stats.sampleTime = updateTime;
								outResult.stats.sessionIndex = sessionIndex;

								for (auto& pair : session.drives)
								{
									auto& updateBusy = pair.second.busyPercent[i];
									u64 updateRead = pair.second.readBytes[i];
									u64 updateWrite = pair.second.writeBytes[i];
									auto& statsDrive = outResult.stats.drives[pair.first];
									statsDrive.busyPercent = updateBusy;
									statsDrive.readPerSecond = u32(float(updateRead) / duration);
									statsDrive.writePerSecond = u32(float(updateWrite) / duration);
								}
								return;
							}

							prevCenterX = centerX;
							prevX = x;
						}
						++reconnectIndex;
					}
				}

				posY += GraphHeight;
			}

			if (!compactFilter && m_config.showDetailedData)
			{
				auto drawText = [&](const StringBufferBase& text, RECT& rect, u32* outWidth)
					{
						if (pos.x >= rect.left && pos.x < rect.right && pos.y >= rect.top && pos.y < rect.bottom && text.StartsWith(TC("Fetched Files")))
							outResult.fetchedFilesSelected = sessionIndex;
					};
				PaintDetailedStats(context, posY, progressRect, session, sessionIt != 0, playTime, drawText);
			}

			if (compactFilter || m_config.showProcessBars)
			{
				u32 processorIndex = 0;
				for (auto& processor : session.processors)
				{
					bool drawProcessorIndex = compactFilter || m_config.showFinishedProcesses;
					if (compactFilter && !std::any_of(processor.processes.begin(), processor.processes.end(), [&](const TraceView::Process& p) { return MatchesFilter(p); }))
					{
						++processorIndex;
						continue;
					}

					if (pos.y < progressRect.bottom && posY + processStepY >= progressRect.top && posY <= progressRect.bottom && pos.y >= posY-1 && pos.y < posY-1 + processStepY)
					{
						int posX = int(m_scrollPosX) + progressRect.left;
						u64 firstTime = MsToTime(u64(Max(0.0, double(progressRect.left - posX) / double(scaleX)) * 1000.0));
						auto first = std::lower_bound(processor.processes.begin(), processor.processes.end(), firstTime, [](const TraceView::Process& p, u64 t) { return p.stop < t; });
						u32 processIndex = u32(first - processor.processes.begin());
						for (auto it = first; it != processor.processes.end(); ++it)
						{
							auto& process = *it;
							int left = posX + int(float(TimeToS(process.start)) * scaleX);

							auto pig = MakeGuard([&]() { ++processIndex; });

							if (left >= progressRect.right)
								break;

							if (left < progressRect.left)
								left = progressRect.left;

							u64 stopTime = process.stop;
							bool done = stopTime != ~u64(0);
							if (!done)
								stopTime = playTime;
							else if (!compactFilter && !m_config.showFinishedProcesses)
								continue;

							drawProcessorIndex = true;

							RECT rect;
							rect.left = left;
							rect.right = posX + int(float(TimeToS(stopTime)) * scaleX);

							if (rect.right <= progressRect.left)
								continue;

							if (!MatchesFilter(process))
								continue;

							rect.right = Max(int(rect.right), left + 1);
							rect.top = posY;
							rect.bottom = posY + int(float(18) * m_zoomValue);

							if (pos.x >= rect.left && pos.x <= rect.right)
							{
								outLocation.sessionIndex = sessionIndex;
								outLocation.processorIndex = processorIndex;
								outLocation.processIndex = processIndex;
								outResult.processSelected = true;
								return;
							}
						}
					}

					if (!processor.processes.empty())
						lastStop = Max(lastStop, processor.processes.back().stop);

					if (drawProcessorIndex)
						posY += processStepY;

					++processorIndex;
				}
			}
			else
			{
				for (auto& processor : session.processors)
					if (!processor.processes.empty())
						lastStop = Max(lastStop, processor.processes.back().stop);
			}

			if (m_config.showWorkers && isFirst)
			{
				int trackIndex = 0;
				for (auto& workTrack : m_traceView.workTracks)
				{
					if (compactFilter && !std::any_of(workTrack.records.begin(), workTrack.records.end(), [&](const TraceView::WorkRecord& w) { return w.start != w.stop && MatchesFilter(w); }))
					{
						++trackIndex;
						continue;
					}
					if (pos.y < progressRect.bottom && posY + processStepY >= progressRect.top && posY <= progressRect.bottom && pos.y >= posY-1 && pos.y < posY-1 + processStepY)
					{
						u32 workIndex = 0;
						int posX = int(m_scrollPosX) + progressRect.left;
						for (auto& work : workTrack.records)
						{
							auto inc = MakeGuard([&](){ ++workIndex; });

							int left = posX + int(float(TimeToS(work.start)) * scaleX);

							if (left >= progressRect.right)
								break;

							if (!MatchesFilter(work))
								continue;

							if (left < progressRect.left)
								left = progressRect.left;

							u64 stopTime = work.stop;
							bool done = stopTime != ~u64(0);
							if (!done)
								stopTime = playTime;

							RECT rect;
							rect.left = left;
							rect.right = posX + int(float(TimeToS(stopTime)) * scaleX);

							if (rect.right <= progressRect.left)
								continue;

							rect.right = Max(int(rect.right), left + 1);
							rect.top = posY;
							rect.bottom = posY + int(float(18) * m_zoomValue);

							if (pos.x >= rect.left && pos.x <= rect.right)
							{
								outResult.workTrack = trackIndex;
								outResult.workIndex = workIndex;
								outResult.workSelected = true;
								return;
							}
						}
					}
					++trackIndex;
					posY += processStepY;
				}
			}
		}

		m_contentWidth = m_progressRectLeft + Max(0, int(TimeToS((lastStop != 0 && lastStop != ~u64(0)) ? lastStop : playTime) * scaleX));
		m_contentHeight = posY - int(m_scrollPosY) + processStepY + 14;
	}

	void Visualizer::PaintAll(PaintContext& context, const RECT& clientRect)
	{
		const bool compactFilter = IsFilterCompactView();
		m_filterCompactRect = {};
		m_filterPanelRect = {};
		m_tooltipSourceLinks.clear(); m_tooltipBounds = {}; m_tooltipDetailsRect = {}; m_errorCountRect = {};
		m_tooltipTextRuns.clear(); m_tooltipTextReport = nullptr;
		const int GraphHeight = GetGraphHeight();
		SyncSessionDisplay();
		u64 playTime = GetPlayTime();

		context.SetTextColor(m_textColor);
		context.SetPen(m_textPen);

		if (m_traceView.sessions.empty())
		{
			PaintEmptyScreen(context);
			PaintSummaryButtons(context);
			if (m_helpVisible) PaintHelpTooltip(context);
			if (m_contextMenuOpen) PaintContextMenu(context);
			PaintZoomFeedback(context, GetTime());
			return;
		}

		if (m_traceView.version && (m_traceView.version < TraceReadCompatibilityVersion || m_traceView.version > TraceVersion))
		{
			if (!m_traceView.finished)
			{
				StringBuffer<> str;
				str.Appendf(TC("Unsupported trace version %u (Versions supported are %u to %u)"), m_traceView.version, TraceReadCompatibilityVersion, TraceVersion);
				context.SetTextColor(m_textWarningColor);
				context.SetFont(m_popupFont);
				DrawCenteredText(context, &str, 1, nullptr);
			}
			else
			{
				m_traceView.Clear();
				FinishIncompatible();
				PaintEmptyScreen(context);
			}
			return;
		}

		if (IsActiveWorkView())
			PaintActiveWorkView(context);
		else
		{
		UpdateLaneGutter();
		int posY = int(m_scrollPosY) + (IsCompactView() ? GetSummaryHeight() : 0);
		float scaleX = 50.0f*m_zoomValue*m_config.horizontalScaleValue;
		const float scrollFractionX = m_scrollPosX - float(int(m_scrollPosX));

		RECT progressRect = clientRect;
		progressRect.left += m_progressRectLeft;

		if (m_config.showTimeline)
			progressRect.bottom = GetTimelineTop();
		if (IsCompactView())
			progressRect.top = GetSummaryHeight();

		u64 lastStop = 0;

		context.SetFont(m_defaultFont);

		auto drawStatusText = [&](StringView text, LogEntryType type, int posX, int endX, bool moveY, bool underlined = false, bool centered = false)
			{
				Font& activeFont = context.GetFont();
				RECT rect;
				rect.left = posX;
				rect.right = endX;
				rect.top = posY;// + activeFont.offset;
				rect.bottom = posY + activeFont.height + 2;
				context.SetTextColor(type == LogEntryType_Info ? m_textColor : (type == LogEntryType_Error ? m_textErrorColor : m_textWarningColor));

				if (centered)
					posX += ((endX - posX) - context.GetTextSize(text).cx)/2;
				if (underlined)
					context.SetFont(activeFont, true);
				context.Text(posX, posY, text, &rect);
				if (underlined)
					context.SetFont(activeFont);
				if (moveY)
					posY = rect.bottom;
			};

		auto drawIndentedText = [&](const StringView& text, LogEntryType type, int indent, bool moveY, bool underlined = false)
			{
				int posX = 5 + indent*m_defaultFont.height;
				drawStatusText(text, type, posX, clientRect.right, moveY, underlined);
			};

		if (!IsCompactView())
			m_statusLinks.clear();

		if (!IsCompactView() && m_config.showStatus && !m_traceView.title.empty())
			drawIndentedText(m_traceView.title, LogEntryType_Info, 1, true);

		if (!IsCompactView() && m_config.showProgress && m_traceView.progressProcessesTotal)
		{
			drawIndentedText(TCV("Progress"), LogEntryType_Info, 1, false);

			Font& activeFont = context.GetFont();

			float progress = float(m_traceView.progressProcessesDone) / float(m_traceView.progressProcessesTotal);
			u32 start = 3 + 6*activeFont.height;
			u32 width = activeFont.height * 18;
			RECT rect;

			{
				rect.top = posY;
				rect.bottom = posY + activeFont.height;

				rect.left = start;
				rect.right = rect.left + int(progress*float(width));//durationMs/100;
				context.FillRect(rect, GetVisibleErrorCount() ? m_processBrushes[0].error : m_processBrushes[0].success);

				rect.left = rect.right;
				rect.right = start + width;
				context.FillRect(rect, m_processBrushes[0].returned);
			}

			if (m_traceView.lastKillProcessTime && playTime >= m_traceView.lastKillProcessTime && playTime < m_traceView.lastKillProcessTime + MsToTime(800))
			{
				rect.left = rect.right + 20;
				rect.right = rect.left + activeFont.height * 7;
				const tchar* killReason = m_traceView.lastKillReason;
				if (!killReason)
					killReason = TC("mem");
				BrushHandle brush = TCV("mem").Equals(killReason) ? m_processBrushes[0].error : m_processBrushes[0].returned;
				context.FillRect(rect, brush);
				StringBuffer<128> text;
				text.Appendf(TC("Killing (%s)"), killReason);
				drawStatusText(text, LogEntryType_Info, rect.left, rect.right, 0, false, true);
			}
			else if (!m_traceView.finished && !m_traceView.sessions[0].memAvail.empty())
			{
				u64 memAvail = *m_traceView.sessions[0].memAvail.rbegin();
				u32 estPct = 100u - u32(memAvail * 100ull / m_traceView.sessions[0].memTotal);
				bool isThrottling = m_traceView.lastSpawningDelayStartTime && playTime >= m_traceView.lastSpawningDelayStartTime && playTime < m_traceView.lastSpawningDelayEndTime + MsToTime(500);

				u32 barWidth = activeFont.height * 8;
				rect.left = rect.right + 20;
				rect.right = rect.left + barWidth;

				// Gray background
				context.FillRect(rect, m_processBrushes[0].returned);

				// Fill proportional to estimated usage
				u32 fillPct = Min(estPct, 100u);
				RECT fillRect = rect;
				fillRect.right = fillRect.left + int(float(fillPct) / 100.0f * float(barWidth));
				BrushHandle fillBrush = isThrottling ? m_processBrushes[0].warning : m_processBrushes[0].success;
				if (fillPct > 0)
					context.FillRect(fillRect, fillBrush);

				StringBuffer<64> memText;
				if (isThrottling)
					memText.Appendf(TC("Throttling %u%%"), estPct);
				else
					memText.Appendf(TC("Mem %u%%"), estPct);
				drawStatusText(memText, LogEntryType_Info, rect.left, rect.right, 0, false, true);
			}
			else if (m_traceView.lastSpawningDelayStartTime && playTime >= m_traceView.lastSpawningDelayStartTime && playTime < m_traceView.lastSpawningDelayEndTime + MsToTime(500))
			{
				rect.left = rect.right + 20;
				rect.right = rect.left + activeFont.height * 7;
				context.FillRect(rect, m_processBrushes[0].warning);
				drawStatusText(TCV("Throttling (mem)"), LogEntryType_Info, rect.left, rect.right, 0, false, true);
			}

			#if 0
			if (!m_traceView.finished && !m_traceView.sessions[0].cpuLoad.empty())
			{
				u32 cpuLoad = u32(*m_traceView.sessions[0].cpuLoad.rbegin() * 100.0f);
				rect.left = rect.right + 20;
				u32 barWidth = activeFont.height * 8;
				rect.right = rect.left + barWidth;
				context.FillRect(rect, m_processBrushes[0].returned);
				StringBuffer<64> memText;
				memText.Appendf(TC("Cpu %u%%"), cpuLoad);
				drawStatusText(memText, LogEntryType_Info, rect.left, rect.right, 0, false, true);
			}
			#endif

			// This is last since drawIndentedText line feeds
			{
				StringBuffer<> str;
				str.Appendf(TC("%u%%    %u / %u"), u32(progress*100.0f), m_traceView.progressProcessesDone, m_traceView.progressProcessesTotal);

				const tchar* remoteDisabled = TC(""); // TODO: Only show this in "advanced mode" m_traceView.remoteExecutionDisabled ? TC("   (Remote spawn disabled)") : TC("");
				str.Append(remoteDisabled);

				if (u32 active = m_traceView.totalProcessActiveCount)
					str.Appendf(TC("   (%u active)"), active);

				drawIndentedText(str, LogEntryType_Info, 6, true);
			}
		}

		if (!IsCompactView() && m_config.showStatus && !m_traceView.statusMap.empty())
		{
			u32 lastRow = ~0u;
			u32 row = ~0u;
			Font& activeFont = context.GetFont();
			for (auto& kv : m_traceView.statusMap)
			{
				auto& status = kv.second;
				if (status.text.empty())
					continue;
				row = u32(kv.first >> 32);
				if (lastRow != ~0u && lastRow != row)
					posY += activeFont.height + 2;
				lastRow = row;
				u32 column = u32(kv.first & ~0u);
				if (row == 1 && column == 6 && NeedsCacheStatusHeading())
					drawIndentedText(TCV("Cache"), LogEntryType_Info, 1, false);
				LogEntryType type = status.type;
				if (!status.link.empty())
				{
					int posX = 5 + int(column)*m_defaultFont.height;
					RECT link{posX, posY, Min(int(clientRect.right), posX + int(context.GetTextSize(status.text).cx)), posY + activeFont.height + 2};
					if (BeginStatusLink(context, link, status.link))
						type = LogEntryType_Info;
				}
				drawIndentedText(status.text, type, column, false, !status.link.empty());
			}
			if (row != ~0u)
				posY += activeFont.height + 2;

			context.SetTextColor(m_textColor);
			posY += 3;
		}

		if (IsCompactView())
			context.PushClip({0, progressRect.top, m_clientWidth, Max(int(progressRect.top), int(progressRect.bottom))});

		if (!compactFilter && m_config.showActiveProcessGraph)
		{
			if (posY + GraphHeight > progressRect.top && posY < progressRect.bottom)
			{
				int graphBaseY = posY + GraphHeight - 4;
				double graphHeight = double(GraphHeight - 6);

				Vector<POINT> line;

				context.SetPen(m_activeProcPen);
				bool isFirstUpdate = true;
				bool isFirstDraw = true;
				u64 prevValue = 0;
				int prevX = 0;
				int prevY = 0;

				float timeScale = (m_config.horizontalScaleValue*m_zoomValue)*50.0f;
				float time = 0;
				float playTimeS = TimeToS(playTime);
				u32 activeProcessCountIndex = 0;
				u16 count = 0;
				while (time < playTimeS && activeProcessCountIndex < m_traceView.activeProcessCounts.size())
				{
					int posX = progressRect.left + int(m_scrollPosX) + int(time*timeScale);
					if (posX >= clientRect.right)
						break;

					while (activeProcessCountIndex < m_traceView.activeProcessCounts.size())
					{
						auto& entry = m_traceView.activeProcessCounts[activeProcessCountIndex];
						count = entry.count;
						if (float(TimeToMs(entry.time))/1000.0f > time)
							break;
						++activeProcessCountIndex;
					}

					int x = posX;
					int y = graphBaseY;

					double div = double(m_traceView.maxActiveProcessCount);
					y -= int(double(count) * graphHeight / div);

					if (prevValue <= 0)
						prevY = y;

					if (x > clientRect.left)
					{
						if (isFirstUpdate)
						{
							line.push_back({ x, y });
							isFirstDraw = false;
						}
						else
						{
							if (isFirstDraw)
								line.push_back({ prevX, prevY });
							line.push_back({ x, y });
							isFirstDraw = false;
						}
					}
					if (x > clientRect.right)
						break;
					isFirstUpdate = false;
					prevX = x;
					prevY = y;
					prevValue = count;

					time += 0.25f;
				}
				context.SetScrollOffsetX(scrollFractionX);
				if (line.size() > 1)
					context.Polyline(0, line);
				context.SetScrollOffsetX(0);
			}
			posY += GraphHeight;
		}

		if (!compactFilter && m_config.showActiveProcesses && !m_trace.m_activeProcesses.empty())
		{
			auto drawBox = [&](u64 start, u64 stop, int height, bool selected, bool inProgress)
				{
					//int left = 3 + 6*m_activeFont.height;
					//int right = rect.left + durationMs/100;
					int posX = int(m_scrollPosX) + progressRect.left;
					bool done = stop != ~u64(0);
					if (!done)
						stop = playTime;
					int left = posX + int(float(TimeToS(start)) * scaleX);
					int right = posX + int(float(TimeToS(stop)) * scaleX) - 1;

					RECT rect;
					rect.left = left;
					rect.right = right;
					rect.top = posY;
					rect.bottom = posY + height;
					context.FillRect(rect, inProgress ? m_processBrushes[selected].inProgress : m_processBrushes[selected].success);
					return rect;
				};

			m_activeProcessCountHistory[m_activeProcessCountHistoryIterator++ % sizeof_array(m_activeProcessCountHistory)] = u32(m_trace.m_activeProcesses.size());

			context.SetScrollOffsetX(scrollFractionX);
			PaintActiveProcesses(context, posY, [&](TraceView::ProcessLocation& processLocation, u32 boxHeight, bool firstWithHeight)
				{
					auto& session = m_trace.GetSession(m_traceView, processLocation.sessionIndex);
					TraceView::Process& process = session.processors[processLocation.processorIndex].processes[processLocation.processIndex];

					bool selected = !m_contextMenuOpen && m_processSelected && m_processSelectedLocation == processLocation;

					if (m_config.showFinishedProcesses)
					{
						u32 index = processLocation.processIndex;
						while (index > 0)
						{
							--index;
							TraceView::Process& process2 = session.processors[processLocation.processorIndex].processes[index];
							drawBox(process2.start, process2.stop, boxHeight, false, false);
						}
					}

					RECT boxRect = drawBox(process.start, process.stop, boxHeight, selected, true);

					u32 v = boxHeight;// - 1;

					if (v > 4 && (v >= 11 || TStrcmp(m_backend.GetName(), TC("D2D")) != 0))
					{
						u32 fontIndex = Min(v, u32(sizeof_array(m_activeProcessFont) - 1));
						Font& font = m_activeProcessFont[fontIndex];
						if (!font.handle)
							UpdateFont(font, fontIndex - 1, false, true);
						if (firstWithHeight)
							context.SetFont(font);

						StringBuffer<> str;
						auto firstPar = -1;//process.description.find_first_of('(');
						if (firstPar != -1 && process.description.back() == ')')
						{
							str.Append(process.description.c_str() + firstPar + 1).Resize(str.count-1);
							str.Append(TCV("  ")).Append(process.description.c_str(), firstPar);
						}
						else
							str.Append(process.description);

						if (process.isRemote)
							str.Append(TCV(" [")).Append(session.name).Append(']');
						else if (process.type == TraceView::ProcessType_CacheFetchTest || process.type == TraceView::ProcessType_CacheFetchDownload)
							str.Append(TCV(" [cache]"));
						if (boxRect.left < 0)
							str.Appendf(TC("   %s"), TimeToText(playTime - process.start, true).str);
						context.SetTextColor(selected ? m_textColor : m_processTextColor);
						context.TextInBar(Max(int(boxRect.left + 3), 1), boxRect, str);
						context.SetTextColor(m_textColor);
					}
				});
			context.SetScrollOffsetX(0);
		}

		int boxHeight = m_config.boxHeight;
		int stepY = int(boxHeight) + 2;
		int processStepY = boxHeight + 1;

		Vector<SessionRec> sortedSessions;
		sortedSessions.resize(m_traceView.sessions.size());

		Populate(sortedSessions.data(), m_traceView, m_config.SortActiveRemoteSessions);
		m_sessionHeaderHasErrors = false;
		m_sessionHeaderHasProxy = false;
		for (size_t i = 1; i < m_traceView.sessions.size(); ++i)
		{
			auto& headerSession = m_traceView.sessions[i];
			m_sessionHeaderHasErrors |= headerSession.processErrorCount != 0;
			m_sessionHeaderHasProxy |= headerSession.proxyCreated || !headerSession.proxyName.empty();
		}

		u32 visibleBoxes = 0;

		TraceView::ProcessLocation processLocation { 0, 0, 0 };
		for (u32 sessionIt = 0, sessionEnd = u32(m_traceView.sessions.size()); sessionIt != sessionEnd; ++sessionIt)
		{
			bool isFirst = sessionIt == 0;
			auto& session = *sortedSessions[sessionIt].session;
			bool hasUpdates = !session.updates.empty();
			if (!isFirst)
			{
				if (!hasUpdates && session.processors.empty())
					continue;

				if (!compactFilter && !m_config.showFinishedProcesses && session.disconnectTime != ~u64(0))
					continue;
			}

			processLocation.sessionIndex = sortedSessions[sessionIt].index;
			if (!compactFilter && !isFirst)
				posY += 3;

			if (!compactFilter && m_config.showTitleBars)
			{
				if (IsCompactView())
				{
					if (posY + m_sessionStepY >= progressRect.top && posY < progressRect.bottom)
						PaintSessionHeader(context, session, processLocation.sessionIndex, posY);
				}
				else if (posY + stepY >= progressRect.top && posY <= progressRect.bottom)
				{
					context.SetPen(m_separatorPen);
					context.Line(0, posY, clientRect.right, posY);

					StringBuffer<> text;
					session.GetFullName(text);

					if (hasUpdates && session.disconnectTime == ~u64(0))
					{
						u64 ping = session.ping.back();
						//u64 memAvail = session.updates.back().memAvail;
						//float cpuLoad = session.updates.back().cpuLoad;

						//text.Appendf(TC(" - Cpu: %.1f%%"), cpuLoad * 100.0f);
						//if (memAvail)
						//	text.Appendf(TC(" Mem: %s/%s"), BytesToText(session.memTotal - memAvail).str, BytesToText(session.memTotal).str);
						if (ping)
							text.Appendf(TC(" Ping: %s"), TimeToText(ping, false, m_traceView.frequency).str);
						if (!session.notification.empty())
							text.Append(TCV(" - ")).Append(session.notification);
					}
					else if (!isFirst)
					{
						text.Append(TCV(" - Disconnected"));
						if (!session.notification.empty())
							text.Append(TCV(" (")).Append(session.notification).Append(')');
					}

					bool selected = !m_contextMenuOpen && m_sessionSelectedIndex == processLocation.sessionIndex;

					int textBottom = Min(posY + m_sessionStepY, int(progressRect.bottom));

					RECT rect;
					rect.left = 5;
					rect.right = clientRect.right;
					rect.top = posY;
					rect.bottom = textBottom;

					context.SetTextColor(m_textColor);
					if (selected)
					{
						RECT r2 = rect;
						r2.right = r2.left + context.GetTextSize(text).cx;
						context.FillRect(r2, m_tooltipBackgroundBrush);
					}

					SIZE textSize = context.GetTextSize(text);
					if (textSize.cx)
						session.fullNameWidth = u32(textSize.cx);
					rect.right = PaintSessionFilterCount(context, processLocation.sessionIndex, posY, GetSessionInfoRect(posY).left - 4);
					context.Text(5, posY+2, text, &rect);
					PaintSessionInfoButton(context, processLocation.sessionIndex, posY);
				}
				posY += m_sessionStepY;
			}

			if (!compactFilter && IsSessionCollapsed(processLocation.sessionIndex))
			{
				for (auto& processor : session.processors)
					if (!processor.processes.empty())
						lastStop = Max(lastStop, processor.processes.back().stop);
				continue;
			}

			bool showGraph = !compactFilter && (m_config.showNetworkStats || m_config.showCpuMemStats || m_config.showDriveStats);
			if (showGraph && hasUpdates)
			{
				if (posY + GraphHeight > progressRect.top && posY < progressRect.bottom)
				{
					int posX = int(m_scrollPosX) + progressRect.left;
					int graphBaseY = posY + GraphHeight - 4;
					double graphHeight = double(GraphHeight - 6);

					SyncSessionDisplay();

					auto drawGraph = [&](u32 id, auto& values, auto maxValue, double scale, PenHandle pen, bool accumulatingValue, int offsetY = 0)
						{
							context.SetPen(pen);
							u64 firstTime = MsToTime(u64(Max(0.0, double(progressRect.left - posX) / double(scaleX)) * 1000.0));
							size_t valueCount = Min(session.updates.size(), values.size());
							for (size_t segment = 0; segment <= session.reconnectIndices.size(); ++segment)
							{
								size_t begin = segment ? session.reconnectIndices[segment - 1] : 0;
								size_t end = segment < session.reconnectIndices.size() ? Min(size_t(session.reconnectIndices[segment]), valueCount) : valueCount;
								if (begin >= end)
									continue;
								u32 graphId = id * 1024u + u32(segment);
								u32 backendId = (processLocation.sessionIndex + 1) * 1048576u + graphId;
								auto& cache = m_sessionDisplay[processLocation.sessionIndex].graphs[graphId];
								if (cache.count == end && cache.lastTime == session.updates[end - 1] && cache.lastValue == double(values[end - 1]) &&
									cache.maxValue == double(maxValue) && cache.valueScale == scale && cache.timeScale == scaleX &&
									cache.x == posX && cache.y == graphBaseY && cache.width == m_clientWidth && cache.height == GraphHeight)
								{
									context.Polyline(backendId, cache.points);
									continue;
								}
								cache.count = end; cache.lastTime = session.updates[end - 1]; cache.lastValue = double(values[end - 1]);
								cache.maxValue = double(maxValue); cache.valueScale = scale; cache.timeScale = scaleX;
								cache.x = posX; cache.y = graphBaseY; cache.width = m_clientWidth; cache.height = GraphHeight;
								auto& line = cache.points;
								size_t first = size_t(std::lower_bound(session.updates.begin() + begin, session.updates.begin() + end, firstTime) - session.updates.begin());
								if (first > begin)
									--first;
								line.clear();
								line.reserve(size_t(Max(0, m_clientWidth)) * 4 + 4);
								// Preserve both extrema in a pixel column, in sample order, so short spikes survive zoom-out.
								int bucketX = -2147483647;
								POINT firstPoint{}, lastPoint{}, minPoint{}, maxPoint{};
								size_t minIndex = 0, maxIndex = 0;
								bool haveBucket = false;
								auto flush = [&]()
								{
									if (!haveBucket) return;
									auto append = [&](POINT p) { if (line.empty() || line.back().x != p.x || line.back().y != p.y) line.push_back(p); };
									append(firstPoint);
									if (minIndex <= maxIndex) { append(minPoint); append(maxPoint); }
									else { append(maxPoint); append(minPoint); }
									append(lastPoint);
								};
								for (size_t i = first; i < end; ++i)
								{
									int x = posX + int(TimeToS(session.updates[i]) * scaleX);
									double normalized = 0;
									if (accumulatingValue)
									{
										if (i == begin) continue;
										double duration = TimeToS(session.updates[i] - session.updates[i - 1]);
										if (duration > 0 && scale > 0)
											normalized = double(values[i] - Min(values[i], values[i - 1])) / (duration * scale * graphHeight);
									}
									else
										normalized = maxValue != 0 ? (double(maxValue) - double(values[i]) * scale) / double(maxValue) : -double(values[i]) * scale;
									int y = graphBaseY - int(Max(0.0, Min(normalized, 1.0)) * graphHeight) - offsetY;
									POINT p{ x, y };
									if (!haveBucket || x != bucketX)
									{
										flush();
										bucketX = x;
										firstPoint = minPoint = maxPoint = p;
										minIndex = maxIndex = i;
										haveBucket = true;
									}
									lastPoint = p;
									if (y < minPoint.y) { minPoint = p; minIndex = i; }
									if (y > maxPoint.y) { maxPoint = p; maxIndex = i; }
									if (x > progressRect.right) break;
								}
								flush();
								if (line.size() > 1)
									context.Polyline(backendId, line);
							}
						};

					context.SetScrollOffsetX(scrollFractionX);
					if (m_config.showNetworkStats)
					{
						drawGraph(1, session.networkSend, 100000000000000ull, Max(1.0, double(session.highestSendPerS)) / graphHeight, m_sendPen, true);
						drawGraph(2, session.networkRecv, 100000000000000ull, Max(1.0, double(session.highestRecvPerS)) / graphHeight, m_recvPen, true, 1);
					}

					if (m_config.showCpuMemStats)
					{
						drawGraph(3, session.cpuLoad, 0.0f, -1.0, m_cpuPen, false);
						drawGraph(4, session.memAvail, session.memTotal, 1.0, m_memPen, false);
						if (session.memPhysicalTotal)
							drawGraph(5, session.memPhysicalAvail, session.memPhysicalTotal, 1.0, m_memPhysicalPen, false, 1);
						// In-use samples, not available, so the fraction comes from the scale rather than the inverting maxValue path
						if (session.memPageFileTotal && !session.memPageFileInUse.empty() && session.memPageFileInUse.back())
							drawGraph(6, session.memPageFileInUse, 0.0f, -1.0 / double(session.memPageFileTotal), m_memPageFilePen, false, 2);
					}

					if (m_config.showDriveStats)
						for (auto& pair : session.drives)
							if (pair.second.busyHighest)
								drawGraph(5u + u32(pair.first), pair.second.busyPercent, 0, -0.01, m_drivePen, false);
					context.SetScrollOffsetX(0);

				}
				posY += GraphHeight;
			}

			if (!compactFilter && m_config.showDetailedData)
			{
				auto drawText = [&](const StringBufferBase& text, RECT& rect, u32* outWidth)
					{
						if (rect.top > progressRect.bottom)
							return;
						bool selected = m_fetchedFilesSelected == processLocation.sessionIndex && text.StartsWith(TC("Fetched Files"));
						if (selected)
						{
							RECT r2 = rect;
							r2.right = r2.left + context.GetTextSize(text).cx;
							context.FillRect(r2, m_tooltipBackgroundBrush);
						}
						if (rect.bottom > progressRect.bottom)
						{
							rect.bottom = progressRect.bottom;
							context.Text(rect.left, rect.top, text, &rect);
						}
						else
							context.Text(rect.left, rect.top, text, nullptr);
						if (outWidth)
							*outWidth = u32(context.GetTextSize(text).cx);
					};
				bool isRemote = processLocation.sessionIndex != 0;
				PaintDetailedStats(context, posY, progressRect, session, isRemote, playTime, drawText);
			}

			context.SetFont(m_processFont);

			bool shouldDrawText = m_processFont.height >= (TStrcmp(m_backend.GetName(), TC("D2D")) == 0 ? 10 : 5);

			if (compactFilter || m_config.showProcessBars)
			{
				processLocation.processorIndex = 0;
				for (auto& processor : session.processors)
				{
					bool drawProcessorIndex = compactFilter || m_config.showFinishedProcesses;
					if (compactFilter && !std::any_of(processor.processes.begin(), processor.processes.end(), [&](const TraceView::Process& p) { return MatchesFilter(p); }))
					{
						++processLocation.processorIndex;
						continue;
					}

					if (posY + m_sessionStepY >= progressRect.top && posY < progressRect.bottom)
					{
						// Keep the full bar bounds even at the viewport edge. Clipping must
						// not change the baseline or move the label while scrolling.
						const int rectBottom = posY + boxHeight - 1;

						int posX = int(m_scrollPosX) + progressRect.left;
						u64 firstTime = MsToTime(u64(Max(0.0, double(progressRect.left - posX) / double(scaleX)) * 1000.0));
						auto first = std::lower_bound(processor.processes.begin(), processor.processes.end(), firstTime, [](const TraceView::Process& p, u64 t) { return p.stop < t; });
						processLocation.processIndex = u32(first - processor.processes.begin());
						context.SetScrollOffsetX(scrollFractionX, progressRect.left);
						for (auto it = first; it != processor.processes.end(); ++it)
						{
							auto& process = *it;
							int left = posX + int(float(TimeToS(process.start)) * scaleX);

							auto pig = MakeGuard([&]() { ++processLocation.processIndex; });

							if (left >= progressRect.right)
								break;

							u64 stop = process.stop;
							bool done = stop != ~u64(0);
							if (!done)
								stop = playTime;
							else if (!compactFilter && !m_config.showFinishedProcesses)
								continue;

							drawProcessorIndex = true;

							RECT rect;
							rect.left = left;
							rect.right = Max(posX + int(float(TimeToS(stop)) * scaleX) - 1, left + 1);
							rect.top = posY - 1;
							rect.bottom = rectBottom;

							if (rect.right <= progressRect.left)
								continue;

							if (!MatchesFilter(process))
								continue;
							++visibleBoxes;

							bool selected = !m_contextMenuOpen && m_processSelected && m_processSelectedLocation == processLocation;
							if (selected)
								process.bitmapDirty = true;

							PaintProcessRect(context, process, rect, progressRect, selected, false);

							int processWidth = rect.right - rect.left;
							if (shouldDrawText && m_config.ShowProcessText && processWidth > 3)
							{
								context.DrawBarLabel(process, rect, m_processFont, progressRect, process.description, selected ? m_textColor : m_processTextColor, [&](PaintContext& textCacheContext)
									{
										RECT rect2{ 0, int(process.bitmapOffset), 256, int(process.bitmapOffset) + boxHeight };
										RECT rect3 = rect2;
										if (done)
											rect3.right = processWidth;

										PaintProcessRect(textCacheContext, process, rect3, rect2, selected, true);

										textCacheContext.SetTextColor(selected ? m_textColor : m_processTextColor);
										textCacheContext.TextInBar(3, rect2, process.description);

										if (!selected)
											process.bitmapDirty = false;
									});
							}
						}
						context.SetScrollOffsetX(0);

						if (!compactFilter && drawProcessorIndex && (!IsCompactView() || shouldDrawText))
						{
							RECT rect;
							rect.left = 5;
							rect.right = progressRect.left - 2;
							rect.top = posY;
							rect.bottom = rectBottom;

							StringBuffer<> buf;
							buf.AppendValue(u64(processLocation.processorIndex) + 1);
							context.SetTextColor(m_mutedColor);
							context.SetFont(m_laneFont);
							context.TextInBar(5, rect, buf);
							context.SetFont(m_processFont);
							context.SetTextColor(m_textColor);
						}
					}

					if (!processor.processes.empty()) lastStop = Max(lastStop, processor.processes.back().stop);

					++processLocation.processorIndex;

					if (drawProcessorIndex)
						posY += processStepY;
				}
			}
			else
			{
				for (auto& processor : session.processors)
					if (!processor.processes.empty())
						lastStop = Max(lastStop, processor.processes.back().stop);
			}

			if (m_config.showWorkers && isFirst)
			{
				u32 trackIndex = 0;
				for (auto& workTrack : m_traceView.workTracks)
				{
					if (compactFilter && !std::any_of(workTrack.records.begin(), workTrack.records.end(), [&](const TraceView::WorkRecord& w) { return w.start != w.stop && MatchesFilter(w); }))
					{
						++trackIndex;
						continue;
					}
					if (posY + m_sessionStepY >= progressRect.top && posY <= progressRect.bottom)
					{
						const int rectBottom = posY + boxHeight - 1;

						if (!compactFilter && shouldDrawText)
						{
							RECT rect;
							rect.left = 5;
							rect.right = progressRect.left - 5;
							rect.top = posY;
							rect.bottom = rectBottom;

							StringBuffer<> buf;
							buf.AppendValue(u64(trackIndex) + 1);
							context.SetTextColor(m_mutedColor);
							context.SetFont(m_laneFont);
							context.TextInBar(5, rect, buf);
							context.SetFont(m_processFont);
							context.SetTextColor(m_textColor);
						}

						int lastDrawnRight = 0;

						u32 workIndex = 0;
						int posX = int(m_scrollPosX) + progressRect.left;
						context.SetScrollOffsetX(scrollFractionX, progressRect.left);
						for (auto& work : workTrack.records)
						{
							auto inc = MakeGuard([&](){ ++workIndex; });

							if (work.start == work.stop)
								continue;

							float startTime = TimeToS(work.start);

							int left = posX + int(startTime * scaleX);

							if (left >= progressRect.right)
								break;

							if (!MatchesFilter(work))
								continue;

							BrushHandle brush;

							u64 stop = work.stop;

							float stopTime = TimeToS(stop);

							RECT rect;
							rect.left = left;
							rect.right = posX + int(stopTime * scaleX) - 1;
							rect.top = posY - 1;
							rect.bottom = rectBottom;

							if (rect.right <= progressRect.left)
								continue;

							++visibleBoxes;

							rect.right = Max(int(rect.right), left + 1);

							Color color = work.color;
							bool selected = m_workSelected && m_workTrack == trackIndex && m_workIndex == workIndex;
							if (selected)
							{
								work.bitmapDirty = true;
								auto c = (u8*)&color;
								for (u32 j=0; j!=3; ++j)
									c[j] = u8(Min(int(c[j]) + 40, 255));
							}
							else
							{
								if (rect.left + 1 == rect.right)
									if (lastDrawnRight == rect.right)
										continue;
							}

							lastDrawnRight = rect.right;

							bool done = stop != ~u64(0);
							if (done && m_config.DarkMode) // Color only work in dark mode.. hard to see in light mode)
							{
								auto insres = m_coloredBrushes.try_emplace(color);
								if (insres.second)
								{
									auto c = (u8*)&color;
									insres.first->second = m_backend.CreateSolidBrush(RGB(c[2], c[1], c[0]));
								}
								brush = insres.first->second;
							}
							else
							{
								//stop = playTime;
								brush = m_processBrushes[selected].returned;
							}

							auto clampRect = [&](RECT& r) { r.left = Min(Max(r.left, progressRect.left), progressRect.right); r.right = Max(Min(r.right, progressRect.right), progressRect.left); r.top = Max(r.top, progressRect.top); r.bottom = Max(r.top, Min(r.bottom, progressRect.bottom)); };

							RECT visibleRect = rect;
							clampRect(visibleRect);
							context.FillRect(visibleRect, brush);

							int processWidth = rect.right - rect.left;
							if (shouldDrawText && m_config.ShowProcessText && processWidth > 3)
							{
								context.DrawBarLabel(work, rect, m_processFont, progressRect, ToView(work.description), selected ? m_textColor : m_processTextColor, [&](PaintContext& textCacheContext)
									{
										RECT rect2{ 0,int(work.bitmapOffset), 256, int(work.bitmapOffset) + boxHeight };
										textCacheContext.FillRect(rect2, brush);
										textCacheContext.SetTextColor(selected ? m_textColor : m_processTextColor);
										textCacheContext.TextInBar(3, rect2, ToView(work.description));
										if (!selected)
											work.bitmapDirty = false;
									});
							}
						}
						context.SetScrollOffsetX(0);
					}
					++trackIndex;
					posY += processStepY;
				}
			}

			context.SetFont(m_defaultFont);
		}

		context.EndCached();
		if (IsCompactView())
			context.PopClip();

		if (!compactFilter)
		{
			Font& activeFont = context.GetFont();
			for (auto& kv : m_traceView.tables)
			{
				auto& table = kv.second;
				u32 tableOffsetX = activeFont.height*40;
				u32 tableOffsetY = 30;

				u32 rowOffset = activeFont.height + 2;
				u32 columnOffset = table.rowCharWidth * activeFont.height;

				u32 columnIndex = 0;
				u32 rowIndex = 0;
				for (const tchar* item : table.items)
				{
					u32 y = tableOffsetY + rowIndex*rowOffset;
					u32 x = tableOffsetX + columnIndex*columnOffset;
					if (int(x) >= progressRect.right)
						break;

					context.Text(x, y, ToView(item), nullptr);

					++rowIndex;
					if (rowIndex > table.rowMaxCount || int(y) >= progressRect.bottom)
					{
						rowIndex = 0;
						++columnIndex;
					}
				}
			}
		}

		m_contentWidth = m_progressRectLeft + Max(0, int(TimeToS((lastStop != 0 && lastStop != ~u64(0)) ? lastStop : playTime) * scaleX));


		m_contentHeight = posY - int(m_scrollPosY) + stepY + 14;

		float timelineSelected = m_contextMenuOpen ? 0.0f : m_timelineSelected;
		bool timelineSelectedScrolls = true; // A pinned time scrolls, the cursor line follows the mouse

		if (m_config.showTimeline && !m_traceView.sessions.empty())
			PaintTimeline(context);

		if (!m_filterString.empty())
			PaintFilterPanel(context, visibleBoxes);

		if (m_config.showCursorLine && m_mouseOverWindow && !m_contextMenuOpen)
		{
			float timeScale = (m_config.horizontalScaleValue * m_zoomValue)*50.0f;
			float startOffset = -(m_scrollPosX / timeScale);
			POINT pos = context.GetCursorClientPos();;
			timelineSelected = startOffset + float(pos.x - m_progressRectLeft) / timeScale;
			timelineSelectedScrolls = false;
		}

		if (timelineSelected != 0)
		{
			int posX = int(m_scrollPosX) + progressRect.left;
			int left = posX + int(timelineSelected * scaleX);
			int timelineTop = GetTimelineTop();

			// TODO: Draw line up
			context.SetPen(m_cursorPen);
			context.SetScrollOffsetX(timelineSelectedScrolls ? scrollFractionX : 0.0f);
			context.Line(left, IsCompactView() ? GetSummaryHeight() : 2, left, timelineTop);
			context.SetScrollOffsetX(0);
			context.SetPen(m_textPen);

			if (timelineSelected >= 0 && !m_menuOpen)
			{
				StringBuffer<> b;
				u32 milliseconds = u32(timelineSelected * 1000.0f);
				u32 seconds = milliseconds / 1000;
				milliseconds -= seconds * 1000;
				u32 minutes = seconds / 60;
				seconds -= minutes * 60;
				u32 hours = minutes / 60;
				minutes -= hours * 60;
				if (hours)
				{
					b.AppendValue(hours).Append('h');
					if (minutes < 10)
						b.Append('0');
				}
				if (minutes || hours)
				{
					b.AppendValue(minutes).Append('m');
					if (seconds < 10)
						b.Append('0');
				}
				b.AppendValue(seconds).Append('.');
				if (milliseconds < 100)
					b.Append('0');
				if (milliseconds < 10)
					b.Append('0');
				b.AppendValue(milliseconds);

				StringBuffer<128> wt = GetWorldTime(timelineSelected);

				context.SetFont(m_popupFont);
				// The cursor readout must not reset the pinned report's independent scroll position.
				DrawTextLogger logger(context, m_popupFont.height, m_tooltipBackgroundBrush);

				logger.Info(TC("%s (%s)"), b.data, wt.data);
				logger.DrawAtPos(left + 4, timelineTop - 20);
			}
		}

		if (!IsCompactView())
		{
			int boxSide = 8;
			int boxStride = boxSide + 2;
			int top = 5;
			int bottom = top + boxSide;
			int left = progressRect.right - 7 - boxSide;
			int right = progressRect.right - 7;
			bool* values = &m_config.showProgress;
			for (int i = VisualizerFlag_Count - 1; i >= 0; --i)
			{
				context.SetPen(m_buttonSelected == u32(i) ? m_textPen : m_checkboxPen);
				context.Rectangle(left, top, right, bottom);

				if (values[i])
				{
					context.Line(left + 2, top + 2, right - 2, bottom - 2);
					context.Line(right - 3, top + 2, left + 1, bottom - 2);
				}

				left -= boxStride;
				right -= boxStride;
			}

			top -= 2;

			auto drawText = [&](StringView text, COLORREF color)
				{
					context.SetTextColor(color);
					left -= (context.GetTextSize(text).cx) + 5;
					context.Text(left, top, text, nullptr);
				};

			if (m_config.showDriveStats)
			{
				context.SetFont(m_defaultFont);
				drawText(TCV("DRV"), m_driveColor);
			}

			if (m_config.showNetworkStats)
			{
				context.SetFont(m_defaultFont);
				drawText(TCV("SND"), m_sendColor);
				drawText(TCV("RCV"), m_recvColor);
			}

			if (m_config.showCpuMemStats)
			{
				context.SetFont(m_defaultFont);
				drawText(TCV("CPU"), m_cpuColor);
				drawText(TCV("CMT"), m_memColor);
				if (std::any_of(m_traceView.sessions.begin(), m_traceView.sessions.end(), [](const TraceView::Session& s) { return s.memPhysicalTotal != 0; }))
					drawText(TCV("PHY"), m_memPhysicalColor);
				if (std::any_of(m_traceView.sessions.begin(), m_traceView.sessions.end(), [](const TraceView::Session& s) { return s.memPageFileTotal && !s.memPageFileInUse.empty() && s.memPageFileInUse.back(); }))
					drawText(TCV("PGF"), m_memPageFileColor);
			}

			PaintTraceTabs(context);

			context.SetTextColor(m_textColor);
		}

		if (IsCompactView())
			PaintSummary(context);
		}

		// Keep pinned cards while editing/copying, but remove transient hover cards
		// before the native menu is drawn. The selection remains available to actions.
		if (m_menuOpen && !m_selectionPinned) { PaintZoomFeedback(context, GetTime()); return; }
		if (m_contextMenuOpen && !m_selectionPinned) { PaintContextMenu(context); PaintZoomFeedback(context, GetTime()); return; }
		if (m_helpVisible)
			PaintHelpTooltip(context);
		else if (m_buildStatsVisible)
			PaintTooltipReport(context, m_buildStatsReport);
		else if (m_errorsSelected)
			PaintErrorTooltip(context);
		else if (m_processSelected)
			PaintProcessTooltip(context, playTime);
		else if (m_workSelected)
			PaintWorkTooltip(context, playTime);
		else if (m_sessionSelectedIndex != ~0u && (m_sessionInfoSelected || m_selectionPinned))
			PaintSessionTooltip(context);
		else if (m_statsSelected)
			PaintGraphTooltip(context);
		else if (m_activeProcessGraphSelected)
			PaintActiveGraphTooltip(context);
		else if (m_buttonSelected < VisualizerFlag_Count)
		{
			const tchar* tooltip[] =
			{
#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) TC(desc),
				UBA_VISUALIZER_FLAGS1
#undef UBA_VISUALIZER_FLAG
			};

			context.SetFont(m_popupFont);
			DrawTextLogger logger(context, m_popupFont.height, m_tooltipBackgroundBrush, &m_tooltipScroll, m_selectionPinned, m_selectionPinned ? &m_tooltipAnchor : nullptr);
			logger.Info(TC("%s %s"), TC("Show"), tooltip[m_buttonSelected]);
			logger.DrawAtCursor();
		}
		else if (m_buttonSelected == Button_TracePin || m_traceButtonSelected < m_traceButtons.size())
		{
			auto* tab = FindTraceTab(m_buttonSelected == Button_TracePin ? m_currentTraceKey : m_traceTabs[m_traceButtons[m_traceButtonSelected].tabIndex].key);
			if (tab)
			{
				context.SetFont(m_tooltipFont);
				context.SetTextColor(m_textColor);
				bool pin = m_buttonSelected == Button_TracePin || m_tracePinSelected;
				StringView text = pin ? (tab->retained ? TCV("Unpin trace") : TCV("Pin trace to keep it after the build ends")) : ToView(tab->name);
				RECT anchor = m_buttonSelected == Button_TracePin ? GetTracePinRect() : m_traceButtons[m_traceButtonSelected].rect;
				int width = Min(int(context.GetTextSize(text).cx) + 16, Max(1, m_clientWidth - 12));
				int left = Max(6, Min(int(anchor.left), m_clientWidth - width - 6));
				RECT r{left, anchor.bottom + 6, left + width, anchor.bottom + m_tooltipFont.height + 18};
				context.FillRect(r, m_tooltipBackgroundBrush);
				context.TextInBar(left + 8, r, text, &r);
			}
		}
		else if (m_fetchedFilesSelected != ~0u)
		{
			auto& session = m_traceView.sessions[m_fetchedFilesSelected];
			auto& fetchedFiles = session.fetchedFiles;
			if (!fetchedFiles.empty() && !fetchedFiles[0].hint.empty())
			{
				/*
				int colWidth = 500;
				int width = colWidth * 2;
				int height = Min(int(clientRect.bottom), int(fetchedFiles.size() * m_popupFont.height));

				context.SetFont(m_defaultFont);
				DrawTextLogger logger(context, r, m_font.height, m_tooltipBackgroundBrush);
				for (auto& f : fetchedFiles)
				{
				if (f.hint == TC("KnownInput"))
				continue;
				if (logger.rect.top >= r.bottom - m_font.height)
				{
				if (logger.rect.left + colWidth >= r.right)
				{
				logger.Info(TC("..."));
				break;
				}
				logger.rect.top = r.top;
				logger.rect.left += colWidth;
				}
				logger.Info(TC("%s"), f.hint.c_str());
				}
				logger.DrawAtCursor();
				*/
			}
		}
		if (m_contextMenuOpen) PaintContextMenu(context);
		PaintZoomFeedback(context, GetTime());
		context.SetTextColor(m_textColor);
	}

	void Visualizer::PaintProcessRect(PaintContext& context, TraceView::Process& process, RECT rect, const RECT& progressRect, bool selected, bool writingBitmap)
	{
		auto clampRect = [&](RECT& r) { r.left = Min(Max(r.left, progressRect.left), progressRect.right); r.right = Max(Min(r.right, progressRect.right), progressRect.left); r.top = Max(r.top, progressRect.top); r.bottom = Max(r.top, Min(r.bottom, progressRect.bottom)); };
		bool done = process.stop != ~u64(0);

		BrushHandle brush = m_processBrushes[selected].success;
		if (!process.returnedReason.empty())
			brush = process.type == TraceView::ProcessType_CacheFetchTest ? m_processBrushes[selected].cacheMiss : m_processBrushes[selected].returned;
		else if (process.isIdle)
			brush = m_processBrushes[selected].idle;
		else if (!done)
			brush = process.isRacing ? m_processBrushes[selected].inProgressRace : m_processBrushes[selected].inProgress;
		else if (process.type == TraceView::ProcessType_CacheFetchTest)
			brush = m_processBrushes[selected].cacheFetchTest;
		else if (process.type == TraceView::ProcessType_CacheFetchDownload)
			brush = m_processBrushes[selected].cacheFetchDownload;
		else if (process.exitCode == ProcessCancelExitCode)
			brush = m_processBrushes[selected].returned;
		else if (process.exitCode != 0)
			brush = m_processBrushes[selected].error;

		u64 writeFilesTime = process.writeFilesTime;

		// Idle is a worker waiting for work, it has no read/write phases. An idle entry that ends on reuse carries the next
		// process's file stats (and its exit code), which can be many times the idle span.
		if (!done || process.isIdle || process.exitCode != 0 || !m_config.ShowReadWriteColors)
		{
			if (writingBitmap)
				rect.right = 256;
			clampRect(rect);
			context.FillRect(rect, brush);
			return;
		}

		double duration = double(process.stop - process.start);

		RECT main = rect;
		int width = rect.right - rect.left;

		// Head and tail must stay inside the bar. Oversized parts invert main, and FillRect paints an inverted rect
		// across the timeline instead of skipping it.
		double recvPart = duration > 0 ? Min(double(ConvertTime(m_traceView, process.createFilesTime)) / duration, 1.0) : 0.0;
		int headSize = int(recvPart * width);
		if (headSize)
		{
			main.left += headSize;
			RECT r2 = rect;
			r2.right = r2.left + headSize;
			clampRect(r2);
			if (r2.left != r2.right)
				context.FillRect(r2, m_processBrushes[selected].recv);
		}

		double sendPart = duration > 0 ? Min(double(ConvertTime(m_traceView, writeFilesTime)) / duration, 1.0) : 0.0;
		if (int tailSize = Min(int(sendPart * width), width - headSize))
		{
			main.right -= tailSize;
			RECT r2 = rect;
			r2.left = r2.right - tailSize;
			clampRect(r2);
			if (r2.left != r2.right)
				context.FillRect(r2, m_processBrushes[selected].send);
		}

		clampRect(main);
		if (main.left != main.right)
			context.FillRect(main, brush);
	}

	void Visualizer::PaintActiveProcesses(PaintContext& context, int& posY, const Function<void(TraceView::ProcessLocation&, u32, bool)>& drawProcess)
	{
		context.SetFont(m_processFont);
		int startPosY = posY;

		Map<u64, TraceView::ProcessLocation*> activeProcesses;
		u32 remoteCount = 0;
		for (auto& kv : m_trace.m_activeProcesses)
		{
			auto& active = kv.second;
			TraceView::Process& process = m_trace.GetSession(m_traceView, active.sessionIndex).processors[active.processorIndex].processes[active.processIndex];
			u64 start = process.start; //~0llu - process.start;
			activeProcesses.try_emplace(start, &active);
			if (process.isRemote)
				++remoteCount;
		}

		Font& activeFont = context.GetFont();

		u32 maxHeight = m_clientHeight;

		bool fillHeight = ActiveProcessesShouldFillHeight();
		if (fillHeight)
		{
			maxHeight = m_clientHeight - posY;
			if (m_config.showTimeline)
				maxHeight -= GetTimelineHeight();
		}
		else
		{
			u32 maxHeight2 = m_config.maxActiveVisible * (activeFont.height + 2);
			maxHeight = Min(maxHeight, maxHeight2);
		}

		u32 maxSize = Min(m_config.maxActiveProcessHeight, 32u);
		u32 maxSizeMinusOne = maxSize - 1;

		u32 counts[128] = { 0 };

		u32 highestHistoryCount = 0;
		for (u32 i=0; i!= sizeof_array(m_activeProcessCountHistory) - 1; ++i)
			highestHistoryCount = Max(highestHistoryCount, m_activeProcessCountHistory[i]);

		u32 activeProcessCount = highestHistoryCount;
		counts[0] = activeProcessCount;
		u32 totalHeight = counts[0]*2;
		while (totalHeight < maxHeight && counts[maxSizeMinusOne] != activeProcessCount)
		{
			bool changed = false;
			for (u32 i=0; i!=maxSizeMinusOne; ++i)
			{
				if (counts[i] && counts[i] > counts[i+1]*2 + 1)
				{
					--counts[i];
					++counts[i+1];
					++totalHeight;
					changed = true;
				}
			}
			if (!changed)
			{
				for (u32 j=0; j!=maxSizeMinusOne; ++j)
				{
					if (!counts[j])
						continue;
					++counts[j + 1];
					--counts[j];
					++totalHeight;
					break;
				}
			}
		}

		auto it = activeProcesses.begin();
		auto itEnd = activeProcesses.end();
		int endY = int(startPosY + maxHeight);
		for (u32 i=0;i!=maxSize;++i)
		{
			u32 v = maxSizeMinusOne - i;
			u32 boxHeight = v + 1;

			for (u32 j=0;j!=counts[v];++j)
			{
				if (it == itEnd || posY >= endY)
					break;
				auto& active = *it->second;
				++it;
				drawProcess(active, boxHeight, j == 0);
				posY += boxHeight + 1;
			}
		}

		//if (fillHeight)
		//	posY = clientRect.bottom-1;//startPosY; // To prevent vertical scrollbar
		if (fillHeight || counts[maxSizeMinusOne] != activeProcessCount)
			posY = startPosY + maxHeight;
		else
			posY += 3;

		context.SetFont(m_defaultFont);
	}

	void Visualizer::PaintTimeline(PaintContext& context)
	{
		context.SetFont(m_timelineFont);
		context.SetTextColor(m_mutedColor);
		int top = GetTimelineTop();
		float timeScale = (m_config.horizontalScaleValue*m_zoomValue)*50.0f;
		int number = -int(float(m_scrollPosX)/timeScale);

		int textStepSize = int((5.0f / timeScale) + 1) * 5;
		if (textStepSize > 150)
			textStepSize = 600;
		else if (textStepSize > 120)
			textStepSize = 300;
		else if (textStepSize > 90)
			textStepSize = 240;
		else if (textStepSize > 45)
			textStepSize = 120;
		else if (textStepSize > 30)
			textStepSize = 60;
		else if (textStepSize > 10)
			textStepSize = 30;

		int lineStepSize = textStepSize / 5;

		RECT progressRect = { 0, 0, m_clientWidth, m_clientHeight };
		progressRect.left += m_progressRectLeft;
		// Same integer mapping as the process bars so ticks and bars can't drift a pixel apart
		int originX = progressRect.left + int(m_scrollPosX);

		context.SetPen(m_checkboxPen);
		context.SetScrollOffsetX(m_scrollPosX - float(int(m_scrollPosX)));
		Vector<u32> lines;
		Vector<POINT> points;

		while (true)
		{
			int pos = originX + int(float(number)*timeScale);
			if (pos >= m_clientWidth)
				break;

			int lineBottom = top + 5;
			if (!(number % textStepSize))
			{
				bool shouldDraw = true;
				int seconds = number;
				StringBuffer<> buffer;
				if (seconds >= 60)
				{
					int min = seconds / 60;
					seconds -= min * 60;
					if (!seconds)
					{
						buffer.Appendf(TC("%um"), min);
						lineBottom += 4;
					}
				}
				if (!number || seconds)
					buffer.Appendf(TC("%u"), seconds);

				if (shouldDraw)
				{
					SIZE s = context.GetTextSize(buffer);
					RECT textRect;
					textRect.top = top + 8;
					textRect.bottom = textRect.top + m_timelineFont.height;
					textRect.right = pos + s.cx/2;
					textRect.left = pos - s.cx/2;
					context.Text(textRect.left, textRect.top, buffer, nullptr);
				}
			}
			if (!(number % lineStepSize))
			{
				points.push_back({pos, top});
				points.push_back({pos, lineBottom});
				lines.push_back(2);
			}

			++number;
		}

		points.push_back({m_contentWidth, top - 25});
		points.push_back({m_contentWidth, top});
		lines.push_back(2);

		context.PolyPolyline(points.data(), lines.data(), int(lines.size()));
		context.SetScrollOffsetX(0);
		context.SetTextColor(m_textColor);
	}

	void Visualizer::PaintDetailedStats(PaintContext& context, int& posY, const RECT& progressRect, TraceView::Session& session, bool isRemote, u64 playTime, const DrawTextFunc& drawTextFunc)
	{
		int stepY = context.GetFont().height;
		int startPosY = posY;
		int posX = progressRect.left + 5;
		int maxY = posY + stepY;
		u32 maxTextWidth = 0;

		RECT textRect;
		auto drawText = [&](const tchar* format, ...)
			{
				textRect.top = posY;
				textRect.bottom = posY + 20;
				textRect.left = posX;
				textRect.right = posX + 1000;
				posY += stepY;
				StringBuffer<> str;
				va_list arg;
				va_start(arg, format);
				str.Append(format, arg);
				va_end(arg);
				u32 lastTextWidth = 0;
				drawTextFunc(str, textRect, &lastTextWidth);
				maxTextWidth = Max(maxTextWidth, lastTextWidth);
				maxY = Max(maxY, posY);
			};

		if (isRemote)
		{
			drawText(TC("Finished Processes: %u"), session.processExitedCount);
			drawText(TC("Active Processes: %u"), session.processActiveCount);
			drawText(TC("ClientId: %u  TcpCount: %u"), session.clientUid.data1, session.connectionCount.empty() ? 1 : session.connectionCount.back());

			if (session.disconnectTime == ~u64(0))
			{
				if (session.proxyCreated)
					drawText(TC("Proxy(HOSTED): %s"), session.proxyName.c_str());
				else if (!session.proxyName.empty())
					drawText(TC("Proxy: %s"), session.proxyName.c_str());
				else
					drawText(TC("Proxy: None"));
			}

			bool hasFileDetails = !session.fetchedFiles.empty() || !session.storedFiles.empty();

			if (!hasFileDetails)
			{
				posY = startPosY;
				posX += maxTextWidth + 15;
			}

			if (!session.updates.empty())
			{
				auto updateTime = session.updates.back();
				auto updateSend = session.networkSend.back();
				auto updateRecv = session.networkRecv.back();
				u64 sendPerS = 0;
				u64 recvPerS = 0;
				float duration = TimeToS(updateTime - session.prevUpdateTime);
				if (duration != 0)
				{
					sendPerS = u64(float(updateSend - session.prevSend) / duration);
					recvPerS = u64(float(updateRecv - session.prevRecv) / duration);
				}
				drawText(TC("Recv: %s (%sit/s)"), BytesToText(updateRecv), BytesToText(recvPerS*8));
				drawText(TC("Send: %s (%sit/s)"), BytesToText(updateSend), BytesToText(sendPerS*8));
			}

			int fileWidth = 700;

			auto drawFiles = [&](const tchar* fileType, Vector<TraceView::FileTransfer>& files, u64 count, u64 bytes, u64 activeCount, u32& maxVisibleFiles)
				{
					textRect.left = posX;
					textRect.right = posX + fileWidth;
					drawText(TC("%s Files: %u (%u) %s"), fileType, u32(count), u32(activeCount), BytesToText(bytes));
					u32 fileCount = 0;
					for (auto rit = files.rbegin(), rend = files.rend(); rit != rend; ++rit)
					{
						TraceView::FileTransfer& file = *rit;
						if (file.stop != ~u64(0))
							continue;
						u64 time = 0;
						if (file.start < playTime)
							time = playTime - file.start;

						if ((((u8*)&file.key)[19] & IsProxyMask) != 0)
							drawText(TC("%s (proxy) %s"), file.hint.c_str(), TimeToText(time, true).str);
						else if (file.size == 0)
							drawText(TC("%s (calc) %s"), file.hint.c_str(), TimeToText(time, true).str);
						else
							drawText(TC("%s (%s) %s"), file.hint.c_str(), BytesToText(file.size).str, TimeToText(time, true).str);

						if (fileCount++ > 5)
							break;
					}
					posY += stepY * (maxVisibleFiles - fileCount);
					maxVisibleFiles = Max(maxVisibleFiles, fileCount);
				};

			Vector<TraceView::FileTransfer> fetchedFiles;
			for (auto& kv : session.fetchedFilesActive)
				fetchedFiles.push_back(session.fetchedFiles[kv.second]);
			std::sort(fetchedFiles.begin(), fetchedFiles.end(), [](const TraceView::FileTransfer& a, const TraceView::FileTransfer& b) { return a.start > b.start; });

			if (hasFileDetails)
			{
				posY = startPosY;
				posX += maxTextWidth + 15;
			}
			drawFiles(TC("Fetched"), fetchedFiles, session.fetchedFilesCount, session.fetchedFilesBytes, session.fetchedFilesActive.size(), session.maxVisibleFiles);
			if (hasFileDetails)
			{
				posY = startPosY;
				posX += fileWidth;
			}
			drawFiles(TC("Stored"), session.storedFiles, session.storedFilesCount, session.storedFilesBytes, session.storedFilesActive.size(), session.maxVisibleFiles);
		}
		else
		{
			if (m_traceView.totalProcessActiveCount || m_traceView.totalProcessExitedCount)
			{
				drawText(TC("Finished Processes: %u (local: %u)"), m_traceView.totalProcessExitedCount, session.processExitedCount);
				drawText(TC("Active Processes: %u (local: %u)"), m_traceView.totalProcessActiveCount, session.processActiveCount);
				drawText(TC("Active Helpers: %u"), Max(1u, m_traceView.activeSessionCount) - 1);
			}

			if (session.highestSendPerS > 0.0f || session.highestRecvPerS > 0.0f)
			{
				auto updateTime = session.updates.back();
				auto updateSend = session.networkSend.back();
				auto updateRecv = session.networkRecv.back();
				if (updateSend || updateRecv)
				{
					u64 sendPerS = 0;
					u64 recvPerS = 0;
					float duration = TimeToS(updateTime - session.prevUpdateTime);
					if (duration != 0)
					{
						sendPerS = u64(float(updateSend - session.prevSend) / duration);
						recvPerS = u64(float(updateRecv - session.prevRecv) / duration);
					}

					drawText(TC("Recv: %s (%sit/s)"), BytesToText(updateRecv), BytesToText(recvPerS*8));
					drawText(TC("Send: %s (%sit/s)"), BytesToText(updateSend), BytesToText(sendPerS*8));
				}
			}

			if (!session.updates.empty())
			{
				posY = startPosY;
				posX += maxTextWidth + 10;

				for (auto& pair : session.drives)
				{
					auto& drive = pair.second;

					u64 readPerS = 0;
					u64 writePerS = 0;

					u64 updateCount = session.updates.size();
					float duration = TimeToS(session.updates.back() - session.prevUpdateTime);
					if (duration != 0 && updateCount > 1)
					{
						readPerS = u64(float(drive.readBytes.back()) / duration);
						writePerS = u64(float(drive.writeBytes.back()) / duration);
					}

					drawText(TC("%c: Rd %s (%s/s) Wr %s (%s/s) "), pair.first, BytesToText(drive.totalReadBytes).str, BytesToText(readPerS).str, BytesToText(drive.totalWriteBytes).str, BytesToText(writePerS).str);
				}
			}
		}

		posY = maxY;
	}

	void Visualizer::PrintCacheWriteStats(Logger& logger, u32 processId)
	{
		auto findIt = m_traceView.cacheWrites.find(processId);
		if (findIt == m_traceView.cacheWrites.end())
			return;
		TraceView::CacheWrite& write = findIt->second;
		logger.Info(TC(""));
		logger.Info(TC("  -------- Cache write stats ----------"));
		if (write.end)
		{
			logger.Info(TC("  Duration                    %9s"), TimeToText(write.end - write.start).str);
			logger.Info(TC("  Success                     %9s"), write.success ? TC("true") : TC("false"));

			BinaryReader reader(write.stats.data(), 0, write.stats.size());
			CacheSendStats stats;
			if (m_traceView.version < 45)
			{
				stats.sendFile.bytes = reader.Read7BitEncoded();
				stats.sendFile.count = 1;
			}
			else
				stats.Read(reader, m_traceView.version);
			stats.Print(logger, m_traceView.frequency);
		}
		else
		{
			logger.Info(TC("  In progress..."));
		}
	}

	void Visualizer::WriteProcessStats(Logger& out, const TraceView::Process& process)
	{
		bool hasExited = process.stop != ~u64(0);
		out.Info(TC("  %s"), process.description.c_str());
		out.Info(TC("  ProcessId: %u"), process.id);
		out.Info(TC("  Start:     %s"), TimeToText(process.start, true).str);
		if (hasExited)
			out.Info(TC("  Duration:  %s"), TimeToText(process.stop - process.start, true).str);
		if (hasExited && process.exitCode != 0)
			out.Info(TC("  ExitCode:  %u"), process.exitCode);

		if (process.stop != ~u64(0) && process.stats.size())
		{
			out.Info(TC(""));

			BinaryReader reader(process.stats.data(), 0, process.stats.size());
			ProcessStats processStats;
			SessionStats sessionStats;
			StorageStats storageStats;
			KernelStats kernelStats;

			processStats.Read(reader, m_traceView.version);
			if (reader.GetLeft())
			{
				if (process.isRemote || (m_traceView.version >= 36 && !process.isReuse))
					sessionStats.Read(reader, m_traceView.version);
				storageStats.Read(reader, m_traceView.version);
				kernelStats.Read(reader, m_traceView.version);
			}

			out.Info(TC("  ----------- Detours stats -----------"));
			processStats.Print(out, m_traceView.frequency);

			if (!sessionStats.IsEmpty())
			{
				out.Info(TC(""));
				out.Info(TC("  ----------- Session stats -----------"));
				sessionStats.Print(out, m_traceView.frequency);
			}

			if (!storageStats.IsEmpty())
			{
				out.Info(TC(""));
				out.Info(TC("  ----------- Storage stats -----------"));
				storageStats.Print(out, m_traceView.frequency);
			}

			if (!kernelStats.IsEmpty())
			{
				out.Info(TC(""));
				out.Info(TC("  ----------- Kernel stats ------------"));
				kernelStats.Print(out, false, m_traceView.frequency);
			}

			PrintCacheWriteStats(out, process.id);
		}
	}

	void Visualizer::WriteWorkStats(Logger& out, const TraceView::WorkRecord& record)
	{
		out.Info(TC("  %s"), record.description);
		out.Info(TC("  Start:     %s"), TimeToText(record.start, true).str);
		if (record.stop != ~u64(0))
			out.Info(TC("  Duration:  %s"), TimeToText(record.stop - record.start, true).str);
		for (auto& e : record.entries)
			out.Info(TC("   %s (%s)"), e.text, TimeToText(e.time - record.start).str);
	}

	// Logger that appends every line into a TString, used to capture WriteProcessStats/WriteWorkStats output for the clipboard.
	class WriteTextLogger : public Logger
	{
	public:
		WriteTextLogger(TString& out) : m_out(out) {}
		virtual void BeginScope() override {}
		virtual void EndScope() override {}
		virtual void Log(LogEntryType type, const tchar* str, u32 strLen) override { m_out.append(str, strLen).append(TC("\n")); }
		TString& m_out;
	};

	TString Visualizer::GetSelectedSessionInfo()
	{
		TString str;
		auto& session = m_traceView.sessions[m_sessionSelectedIndex];
		StringBuffer<> fullName;
		session.GetFullName(fullName);
		str.append(fullName.data).append(TC("\n"));
		for (auto& line : session.summary)
			str.append(line).append(TC("\n"));
		return str;
	}

	TString Visualizer::GetSelectedProcessInfo()
	{
		TString str;
		WriteTextLogger logger(str);
		const TraceView::Process& process = m_traceView.GetProcess(m_processSelectedLocation);
		WriteProcessStats(logger, process);
		return str;
	}

	TString Visualizer::GetSelectedProcessLog()
	{
		TString str;
		const TraceView::Process& process = m_traceView.GetProcess(m_processSelectedLocation);
		bool isFirst = true;
		for (auto line : process.logLines)
		{
			if (!isFirst)
				str += '\n';
			isFirst = false;
			str += line.text;
		}
		return str;
	}

	TString Visualizer::GetSelectedProcessBreadcrumbs()
	{
		const TraceView::Process& process = m_traceView.GetProcess(m_processSelectedLocation);
		return process.breadcrumbs;
	}

	TString Visualizer::GetSelectedWorkInfo()
	{
		TString str;
		WriteTextLogger logger(str);
		auto& record = m_traceView.workTracks[m_workTrack].records[m_workIndex];
		WriteWorkStats(logger, record);
		return str;
	}

	void Visualizer::PaintEmptyScreen(PaintContext& context)
	{
		StringBuffer<> str[3];
		if (!m_fileName.IsEmpty())
		{
			str[0].Append(TCV("Loading trace file"));
		}
		else
		{
			str[1].Append(TCV("Click here to open trace file"));
			if (m_listenChannel.count)
			{
				str[0].Appendf(TC("Listening for new sessions on channel '%s'"), m_listenChannel.data);
				str[1].Append(TCV(" instead"));
			}
			else
				str[0].Append(TCV("No trace active"));
		}
		u32 rows = GetIncompatibleTraceText(str[2]) ? 3u : 2u;
		context.SetFont(m_popupFont);
		DrawCenteredText(context, str, rows, nullptr);
	}

	void Visualizer::FinishIncompatible()
	{
	}

	void Visualizer::Redraw(bool now)
	{
	}

	void Visualizer::UpdateScrollbars(bool redraw)
	{
	}

	void Visualizer::PostNewTitle(const StringView& title)
	{
	}

	void Visualizer::StopUpdate()
	{
	}

	void Visualizer::GetFontMetrics(int& outFh, int& outOffset, int height)
	{
		outFh = height;
		outOffset = 0;
		if (height <= 13)
		{
			++outFh;
			--outOffset;
		}
		if (height <= 11)
			++outFh;
		if (height <= 9)
			++outFh;
		if (height <= 8)
			++outFh;
		if (height <= 6)
		{
			++outFh;
			--outOffset;
		}
		if (height <= 4)
			--outOffset;
	}

	bool Visualizer::NewTrace(u32 replay, bool paused)
	{
		auto retained = m_pendingTraceData;
		if (!retained)
		{
			TString key = !m_fileName.IsEmpty() ? TC("file:") : TC("named:");
			key += !m_fileName.IsEmpty() ? m_fileName.data : m_newTraceName.data;
			if (auto* tab = FindTraceTab(key)) retained = tab->retained;
			if (!retained && key == m_currentTraceKey && !m_client)
				retained = m_trace.RetainData(m_fileName.IsEmpty() && !m_traceView.finished);
		}
		m_firstErrorObserved = false;
		m_sessionDisplay.clear();
		m_selectionPinned = false;
		m_tooltipScroll = 0;
		m_replay = replay;
		m_paused = paused;
		m_holdTraceForReplay = replay != 0 || paused;
		m_autoScroll = true;
		m_scrollPosX = 0;
		m_scrollPosY = 0;
		Reset();
		StringBuffer<> title;
		GetTitlePrefix(title);

		auto g = MakeGuard([&]()
			{
				if (m_traceView.finished && m_config.AutoScaleHorizontal)
				{
					u64 end = 0;
					for (auto& session : m_traceView.sessions)
						for (auto& processor : session.processors)
							if (!processor.processes.empty() && processor.processes.back().stop != ~u64(0))
								end = Max(end, processor.processes.back().stop);
					if (end)
						m_config.horizontalScaleValue = Max(0.001f, float(m_clientWidth - m_progressRectLeft - 12) / (m_zoomValue * TimeToS(end) * 50.0f));
				}
				// Not a synchronous paint: RefreshTraceTabs calls this before it has
				// removed the previous tab, and an immediate frame from here shows
				// the new trace under the old tab row. The caller's invalidation
				// paints once, after the whole switch.
				Redraw(false);
				UpdateScrollbars(true);
			});

		if (retained)
		{
			if (!m_trace.StartReadRetained(m_traceView, retained, replay != 0)) return false;
			if (m_fileName.IsEmpty()) m_namedTrace.Clear().Append(m_newTraceName);
			PostNewTitle(GetTitlePrefix(title).Append(m_fileName.IsEmpty() ? StringView(m_namedTrace) : StringView(m_fileName)));
		}
		else if (m_client)
		{
			if (!m_trace.StartReadClient(m_traceView, *m_client))
			{
				m_clientDisconnect.Set();
				return false;
			}
			m_namedTrace.Clear().Append(m_newTraceName);
			m_traceView.finished = false;
		}
		else if (!m_fileName.IsEmpty())
		{
			if (!m_trace.ReadFile(m_traceView, m_fileName.data, m_replay != 0)) return false;
			m_traceView.finished = m_replay == 0;
			PostNewTitle(GetTitlePrefix(title).Appendf(TC("%s (v%u) - %s"), m_fileName.data, m_traceView.version, GetWorldTime((u64)0).data));
		}
		else if (m_usingNamed)
		{
			if (!m_trace.StartReadNamed(m_traceView, m_newTraceName.data, true, m_replay != 0))
				return false;
			m_namedTrace.Clear().Append(m_newTraceName);
			PostNewTitle(GetTitlePrefix(title).Appendf(TC("%s (Listening for new sessions on channel '%s')"), m_namedTrace.data, m_listenChannel.data));
		}

		if (m_replay) SetReplayPosition(0);
		RegisterCurrentTrace();
		AutoShowFirstError();
		return true;
	}

	bool Visualizer::UpdateTrace()
	{
		bool changed = false;
		if (!m_paused)
		{
			u64 timeOffset = GetPlayTime();
			if (!m_fileName.IsEmpty())
			{
				if (m_replay)
					m_trace.UpdateReadFile(m_traceView, timeOffset, changed);
			}
			else if (m_client)
			{
				if (!m_trace.UpdateReadClient(m_traceView, *m_client, changed))
					m_clientDisconnect.Set();
			}
			else if (m_usingNamed)
			{
				if (!m_trace.UpdateReadNamed(m_traceView, m_replay ? timeOffset : ~u64(0), changed))
					if (m_listenTimeout.IsCreated())
						m_listenTimeout.Set();
			}
		}

		if (m_traceView.finished)
		{
			m_autoScroll = false;
			StopUpdate();
			changed = true;
		}

		SyncSessionDisplay();
		if (auto* tab = FindTraceTab(m_currentTraceKey))
		{
			u32 errors = GetVisibleErrorCount();
			if ((!tab->finished && m_traceView.finished) || tab->errors != errors) changed = true;
			tab->finished |= m_traceView.finished; tab->errors = errors;
		}
		// Reuse the existing update cadence to expire transient alerts, even with
		// auto-scroll disabled and no newly recorded trace events.
		u32 alertState = IsCompactView() || IsActiveWorkView() ? GetSummaryAlertState() : 0;
		if (alertState != m_lastSummaryAlertState)
		{
			m_lastSummaryAlertState = alertState;
			changed = true;
		}
		if (IsActiveWorkView() && (changed || m_panelLayoutHeight != m_clientHeight || m_panelLayoutWidth != m_clientWidth))
			SyncActiveWorkView(GetTime(), true);

		changed = UpdateAutoscroll() || changed;
		changed = AutoShowFirstError() || changed;
		changed = UpdateSelection() || changed;

		return changed;
	}

	bool Visualizer::UpdateAutoscroll()
	{
		if (!m_autoScroll)
			return false;

		u64 playTime = GetPlayTime();

		int right = m_clientWidth;
		if (right == 0)
			return false;

		float timeS = TimeToS(playTime);

		if (m_config.AutoScaleHorizontal)
		{
			float previousScale = m_config.horizontalScaleValue;
			float previousScroll = m_scrollPosX;
			m_scrollPosX = 0;
			timeS = Max(timeS, 20.0f/m_zoomValue);
			m_config.horizontalScaleValue = Max(float(right - m_progressRectLeft - 2)/(m_zoomValue*timeS*50.0f), 0.001f);
			return previousScroll != m_scrollPosX || previousScale != m_config.horizontalScaleValue;
		}
		else
		{
			float oldScrollPosX = m_scrollPosX;
			m_scrollPosX = Min(0.0f, (float)right - timeS*50.0f*m_config.horizontalScaleValue*m_zoomValue - float(m_progressRectLeft));
			return oldScrollPosX != m_scrollPosX;
		}
	}

	bool Visualizer::UpdateSelection()
	{
		return false;
	}

	void Visualizer::Reset()
	{
		ClearTooltipInteraction();
		m_backend.Reset();
		m_contentWidth = 0;
		m_contentHeight = 0;
		//m_autoScroll = true;
		//m_scrollPosX = 0;
		//m_scrollPosY = 0;
		//m_zoomValue = 0.75f;
		//m_horizontalScaleValue = 1.0f;

		m_startTime = GetTime();
		SetReplayPosition(0, m_startTime);
		m_panelOrder.clear();
		m_panelRows.clear();
		m_processReport.rows.clear();
		m_sessionReport.rows.clear();
		m_graphReport.rows.clear(); m_workReport.rows.clear(); m_activeGraphReport.rows.clear();
		m_errorReport = {}; m_errorCountRect = {}; m_tooltipBounds = {};
		m_buildStatsReport = {};
		m_selectionPinned = false;
		m_contextMenuOpen = false; m_contextMenuRows.clear(); m_contextMenuBounds = {};
		m_tooltipSourceLinks.clear(); m_tooltipActionStatus.clear();
		m_panelLayoutHeight = m_panelLayoutWidth = -1;
		m_panelAnimationActive = false;
		SchedulePanelAnimation(false);

		Unselect();
	}

	bool Visualizer::Unselect()
	{
		ClearTooltipInteraction();
		if (m_buildStatsVisible || m_helpVisible || m_errorsSelected || m_processSelected || m_sessionSelectedIndex != ~0u || m_statsSelected || m_timelineSelected != 0 || m_fetchedFilesSelected != ~0u || m_workSelected || !m_hyperLinkSelected.empty() || m_traceButtonSelected != ~0u || m_buttonSelected != ~0u || m_activeProcessGraphSelected)
		{
			m_helpVisible = false;
			m_buildStatsVisible = false;
			m_errorsSelected = false;
			m_tooltipSourceLinks.clear(); m_tooltipBounds = {}; m_tooltipActionStatus.clear();
			m_processSelected = false;
			m_sessionSelectedIndex = ~0u;
			m_sessionCollapseSelected = false;
			m_sessionInfoSelected = false;
			m_statsSelected = false;
			m_activeProcessGraphSelected = false;
			m_buttonSelected = ~0u;
			m_traceButtonSelected = ~0u;
			m_tracePinSelected = false;
			m_timelineSelected = 0;
			m_fetchedFilesSelected = ~0u;
			m_workSelected = false;
			m_hyperLinkSelected.clear();
			return true;
		}
		return false;
	}

	void Visualizer::UpdateFont(Font& font, int height, bool createUnderline, bool processLabel)
	{
		font.height = height;
		int fh;
		GetFontMetrics(fh, font.offset, height);

		if (font.handle)
			m_backend.DeleteFont(font.handle);
		font.handle = 0;
		if (font.handleUnderlined)
			m_backend.DeleteFont(font.handleUnderlined);
		font.handleUnderlined = 0;

		font.handle = processLabel ? m_backend.CreateProcessFont(m_config.fontName.c_str(), fh, !m_config.DarkMode) : m_backend.CreateFont(m_config.fontName.c_str(), fh, false);
		if (createUnderline)
			font.handleUnderlined = m_backend.CreateFont(m_config.fontName.c_str(), fh, true);
	}

	void Visualizer::UpdateDefaultFont()
	{
		UpdateFont(m_defaultFont, m_config.fontSize, true);
		// Measure on font changes, never during paint or hit testing.
		m_viewButtonWidth = Max(30, m_backend.GetFontTextWidth(m_defaultFont, TCV("View")) + 12);
		m_traceEllipsisWidth = m_backend.GetFontTextWidth(m_defaultFont, TCV("..."));
		for (auto& tab : m_traceTabs) tab.labelWidth = -1;
		UpdateFont(m_summaryFont, Max(18, int(m_config.fontSize) + 3), false);
		m_laneGutterDigits = 0;
		UpdateFont(m_panelFont, m_config.fontSize, false, true);
		UpdateFont(m_panelSmallFont, Max(9, int(m_config.fontSize) - 2), false, true);
		for (auto& font : m_activeProcessFont)
		{
			if (font.handle) m_backend.DeleteFont(font.handle);
			font = {};
		}
		UpdateContextMenuFont();
		UpdateTooltipFonts();
		m_sessionStepY = m_defaultFont.height + 10;
		m_timelineFont = m_defaultFont;
	}

	void Visualizer::UpdateContextMenuFont()
	{
		UpdateFont(m_contextMenuFont, int(m_config.menuFontSize), false);
	}

	void Visualizer::UpdateTooltipFonts()
	{
		auto tooltipFont = [&](Font& font, const tchar* family, int height)
		{
			if (font.handle) m_backend.DeleteFont(font.handle);
			font.handle = m_backend.CreateFont(family, height, false);
			font.height = height; font.offset = 0;
		};
		// Detail cards are intentionally independent of interface/title scaling.
		// They contain dense process/session statistics and should always use the
		// same compact, readable typography.
		#if PLATFORM_WINDOWS
		tooltipFont(m_tooltipFont, TC("Segoe UI"), int(m_config.tooltipFontSize));
		tooltipFont(m_tooltipTitleFont, TC("Segoe UI Semibold"), m_tooltipFont.height + 1);
		#else
		tooltipFont(m_tooltipFont, TC("HelveticaNeue"), int(m_config.tooltipFontSize));
		tooltipFont(m_tooltipTitleFont, TC("HelveticaNeue-Medium"), m_tooltipFont.height + 1);
		#endif
		for (TooltipReport* report : {&m_processReport, &m_sessionReport, &m_errorReport, &m_graphReport, &m_workReport, &m_activeGraphReport, &m_helpReport, &m_buildStatsReport})
			report->layoutWidth = 0;
		m_tooltipCaretWidths.clear();
	}

	void Visualizer::UpdateProcessFont()
	{
		m_zoomValue = 1.0f + float(m_config.boxHeight) / 30.0f;
		int fontHeight = Max(int(m_config.boxHeight) - (TStrcmp(m_backend.GetName(), TC("D2D")) == 0 ? 1 : 2), 1);
		UpdateFont(m_processFont, fontHeight, false, true);
		m_laneGutterDigits = 0;
		UpdateLaneGutter();
	}

	void Visualizer::UpdateLaneGutter()
	{
		if (IsActiveWorkView()) { m_progressRectLeft = 16; return; }
		int fontHeight = Max(1, Min(m_processFont.height, m_defaultFont.height));
		if (!m_laneFont.handle || m_laneFont.height != fontHeight || !m_laneGutterDigits)
		{
			UpdateFont(m_laneFont, fontHeight, false);
			m_laneGutterDigits = 0;
		}
		u32 maxLane = 9;
		if (m_config.showProcessBars)
			for (auto& session : m_traceView.sessions)
				maxLane = Max(maxLane, u32(session.processors.size()));
		if (m_config.showWorkers)
			maxLane = Max(maxLane, u32(m_traceView.workTracks.size()));
		u32 digits = 1;
		for (u32 count = maxLane; count >= 10; count /= 10) ++digits;
		if (digits != m_laneGutterDigits)
		{
			// Tabular digits in the normal UI font; measure once per font/digit count.
			int digitWidth = 0;
			for (tchar digit = '0'; digit <= '9'; ++digit)
				digitWidth = Max(digitWidth, m_backend.GetFontTextWidth(m_laneFont, StringView(&digit, 1)));
			m_laneGutterWidth = Max(18, 10 + int(digits) * digitWidth);
			m_laneGutterDigits = digits;
		}
		bool showNumbers = m_processFont.height >= (TStrcmp(m_backend.GetName(), TC("D2D")) == 0 ? 10 : 5);
		m_progressRectLeft = IsCompactView() ? (showNumbers ? m_laneGutterWidth : 18) : Max(m_laneGutterWidth, int(13 + float(m_processFont.height) * 1.5f));
	}

	void Visualizer::DirtyBitmaps(bool full)
	{
		for (auto& session : m_traceView.sessions)
			for (auto& processor : session.processors)
				for (auto& process : processor.processes)
				{
					process.bitmapDirty = true;
					if (full)
						process.bitmap = 0;
				}

		for (auto& workTrack : m_traceView.workTracks)
			for (auto& work : workTrack.records)
			{
				work.bitmapDirty = true;
				if (full)
					work.bitmap = 0;
			}

		if (!full)
			return;

		m_backend.Reset();
	}

	bool Visualizer::UpdateSelection(POINT pos)
	{
		if (m_selectionPinned || m_menuOpen)
			return false;
		HitTestResult res;
		{
			PaintContext* context = m_backend.CreateContext(m_clientWidth, m_clientHeight);
			HitTest(res, *context, pos);
			m_backend.DeleteContext(context);
		}
		m_activeSection = res.section;

		if (res.errorsSelected == m_errorsSelected && res.processSelected == m_processSelected && res.processLocation == m_processSelectedLocation &&
			res.sessionSelectedIndex == m_sessionSelectedIndex && res.sessionCollapseSelected == m_sessionCollapseSelected &&
			res.sessionInfoSelected == m_sessionInfoSelected &&
			res.statsSelected == m_statsSelected && res.stats == m_stats &&
			res.buttonSelected == m_buttonSelected && res.traceButtonSelected == m_traceButtonSelected && res.tracePinSelected == m_tracePinSelected &&
			res.timelineSelected == m_timelineSelected &&
			res.activeProcessGraphSelected == m_activeProcessGraphSelected && 
			res.activeProcessCount == m_activeProcessCount && 
			res.fetchedFilesSelected == m_fetchedFilesSelected &&
			res.workSelected == m_workSelected && res.workTrack == m_workTrack && res.workIndex == m_workIndex &&
			res.hyperLink == m_hyperLinkSelected)
			return false;
		if (m_errorsSelected != res.errorsSelected || m_processSelected != res.processSelected || !(m_processSelectedLocation == res.processLocation) || m_sessionSelectedIndex != res.sessionSelectedIndex)
		{
			m_tooltipScroll = 0;
			m_tooltipActionStatus.clear(); m_tooltipSourceLinks.clear(); m_tooltipBounds = {};
		}
		m_errorsSelected = res.errorsSelected;
		m_processSelected = res.processSelected;
		m_processSelectedLocation = res.processLocation;
		m_sessionSelectedIndex = res.sessionSelectedIndex;
		m_sessionCollapseSelected = res.sessionCollapseSelected;
		m_sessionInfoSelected = res.sessionInfoSelected;
		m_statsSelected = res.statsSelected;
		m_stats = res.stats;
		m_activeProcessGraphSelected = res.activeProcessGraphSelected;
		m_activeProcessCount = res.activeProcessCount;
		m_buttonSelected = res.buttonSelected;
		m_traceButtonSelected = res.traceButtonSelected;
		m_tracePinSelected = res.tracePinSelected;
		m_timelineSelected = res.timelineSelected;
		m_fetchedFilesSelected = res.fetchedFilesSelected;
		m_workSelected = res.workSelected;
		m_workTrack = res.workTrack;
		m_workIndex = res.workIndex;
		m_hyperLinkSelected = res.hyperLink;
		return true;
	}

	void Visualizer::UnselectAndRedraw()
	{
		if (!m_selectionPinned && (Unselect() || m_config.showCursorLine))
			Redraw(false);
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
