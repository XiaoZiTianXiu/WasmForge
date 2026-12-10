// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"
#include <algorithm>

namespace uba
{
	static TString TraceKey(StringView name, bool file)
	{
		TString key = file ? TC("file:") : TC("named:");
		key.append(name.data, name.count);
		return key;
	}

	Visualizer::TraceTab* Visualizer::FindTraceTab(StringView key)
	{
		for (auto& tab : m_traceTabs) if (key.Equals(tab.key)) return &tab;
		return nullptr;
	}

	void Visualizer::RegisterCurrentTrace()
	{
		bool file = !m_fileName.IsEmpty();
		StringView name = file ? StringView(m_fileName) : StringView(m_namedTrace);
		if (!name.count) return;
		m_currentTraceKey = TraceKey(name, file);
		auto* tab = FindTraceTab(m_currentTraceKey);
		if (!tab)
		{
			tab = &*m_traceTabs.insert(m_traceTabs.begin(), TraceTab{});
			tab->key = m_currentTraceKey; tab->name.assign(name.data, name.count); tab->file = file;
			tab->label = tab->name;
			if (file)
			{
				size_t begin = 0;
				for (size_t i = 0; i < tab->label.size(); ++i) if (tab->label[i] == '/' || tab->label[i] == '\\') begin = i + 1;
				tab->label.erase(0, begin);
			}
		}
		tab->finished |= m_traceView.finished; // Replaying a completed recording does not make its producer live again.
		tab->errors = GetVisibleErrorCount();
		RefreshTraceTabs(false);
	}

	bool Visualizer::RefreshTraceTabs(bool autoSwitch)
	{
		Vector<TString> live;
		{ SCOPED_FUTEX(m_activeTracesLock, lock); live = m_activeTraces; }
		for (auto it = m_dismissedTraceKeys.begin(); it != m_dismissedTraceKeys.end();)
		{
			bool listed = false;
			for (auto& name : live) if (*it == TraceKey(name, false)) { listed = true; break; }
			if (!listed) it = m_dismissedTraceKeys.erase(it); else ++it;
		}
		bool changed = false;
		StringBuffer<128> filter;
		if (!m_config.ShowAllTraces)
		{
			auto owner = GetOwnerInfo();
			if (owner.pid) filter.Appendf(TC("_%s%u"), owner.id, owner.pid);
		}
		bool foundNew = false;
		for (auto& tab : m_traceTabs)
		{
			// A channel snapshot can retain a producer briefly after its terminal
			// marker was parsed. Finished is authoritative: treating that stale entry
			// as live can leave an unpinned completed tab selected indefinitely.
			bool active = !tab.file && !tab.finished && std::find(live.begin(), live.end(), tab.name) != live.end();
			if (tab.live != active) { tab.live = active; changed = true; }
			if (!active && tab.key != m_currentTraceKey) tab.finished = true;
		}
		// Preserve existing order, including pins and completed traces. A batch of
		// new arrivals goes at the front in the channel's newest-first order.
		u32 inserted = 0;
		for (auto& name : live)
		{
			TString key = TraceKey(name, false);
			if (FindTraceTab(key) || std::find(m_dismissedTraceKeys.begin(), m_dismissedTraceKeys.end(), key) != m_dismissedTraceKeys.end()) continue;
			auto& tab = *m_traceTabs.insert(m_traceTabs.begin() + inserted++, TraceTab{});
			tab.key = std::move(key); tab.name = tab.label = name; tab.live = true; changed = true;
			if (!foundNew && ToView(name).EndsWith(filter.data)) { m_pendingAutoTraceKey = tab.key; foundNew = true; }
		}
		auto* current = FindTraceTab(m_currentTraceKey);
		// Pins hold both the recording and focus; pinned details and open menus
		// also keep their trace context until the user dismisses them.
		// An error card pins its selection automatically. It only holds the trace
		// while this visualizer has focus; a real trace pin always holds it.
		bool selectionHoldsTrace = m_selectionPinned && (!m_errorsSelected || HasFocus());
		auto* pending = FindTraceTab(m_pendingAutoTraceKey);
		if (pending && !pending->live) { m_pendingAutoTraceKey.clear(); pending = nullptr; }
		if (autoSwitch && !(current && current->retained) && !selectionHoldsTrace && !m_holdTraceForReplay && !m_client && !m_menuOpen && !m_contextMenuOpen)
		{
			if (pending)
			{
				TString key = pending->key;
				if (ActivateTraceTab(key)) { m_pendingAutoTraceKey.clear(); changed = true; }
				// A still-initializing trace is retried next poll. One this build can
				// never read must not hold the pending slot and block every other trace.
				else if (auto* retry = FindTraceTab(key); !retry || retry->incompatibleVersion) m_pendingAutoTraceKey.clear();
			}
			if (m_pendingAutoTraceKey.empty() && m_fileName.IsEmpty() && (!current || (!current->live && !current->retained)))
			{
				for (auto& name : live)
				{
					TString key = TraceKey(name, false);
					if (current && key == current->key) continue;
					if (auto* candidate = FindTraceTab(key); candidate && candidate->incompatibleVersion) continue;
					if (ToView(name).EndsWith(filter.data) && ActivateTraceTab(key, current && current->finished)) { changed = true; break; }
				}
			}
		}
		for (auto it = m_traceTabs.begin(); it != m_traceTabs.end();)
		{
			if (it->live || it->retained || it->key == m_currentTraceKey) { ++it; continue; }
			// Do not rediscover a finished tab while its producer is still present in
			// the channel's eventually-consistent snapshot.
			if (!it->file && it->finished && std::find(live.begin(), live.end(), it->name) != live.end())
				m_dismissedTraceKeys.push_back(it->key);
			it = m_traceTabs.erase(it); changed = true;
		}
		if (changed)
		{
			m_traceButtons.clear(); m_traceMoreRect = {};
			m_traceButtonSelected = ~0u; m_tracePinSelected = false;
			m_firstTraceTab = Min(m_firstTraceTab, m_traceTabs.empty() ? 0u : u32(m_traceTabs.size() - 1));
		}
		return changed;
	}

	bool Visualizer::ActivateTraceTab(StringView key, bool requireLive)
	{
		auto* tab = FindTraceTab(key);
		if (!tab) return false;
		if (requireLive && (tab->file || tab->finished)) return false;
		if (tab->key == m_currentTraceKey) return true;
		TString name = tab->name; bool file = tab->file;
		// Keep the old view intact if an unpinned producer disappears between the
		// channel poll and click. A lightweight reader validates it before switching.
		auto data = tab->retained;
		if (!data || requireLive)
		{
			TraceReader reader(m_logger); TraceView view;
			auto clear = MakeGuard([&]() { view.Clear(); });
			bool ok = data ? reader.StartReadRetained(view, data, false) : file ? reader.ReadFile(view, name.c_str(), true) : reader.StartReadNamed(view, name.c_str(), true, !requireLive);
			if (!ok) return false;
			if (view.version < TraceReadCompatibilityVersion || view.version > TraceVersion)
			{
				// A producer built against a newer or older trace format is not a
				// transient failure. Remember it so the tab row, the empty screen
				// and the console explain the gap, and so auto-switching stops
				// retrying this trace and moves on to the others.
				if (tab->incompatibleVersion != view.version)
					m_logger.Warning(TC("Cannot open trace %s: it uses trace version %u, this UbaVisualizer supports %u to %u. Rebuild UbaVisualizer to match the build."),
						name.c_str(), view.version, TraceReadCompatibilityVersion, TraceVersion);
				tab->incompatibleVersion = view.version;
				return false;
			}
			tab->incompatibleVersion = 0;
			if (requireLive && view.finished) return false;
			data = reader.RetainData(!file && !view.finished);
			if (!data) return false;
		}
		// NewTrace uses the same retained-source path for a real pin and this
		// temporary race-safe attachment. Only real pins remain in the tab model.
		m_pendingTraceData = data;
		m_fileName.Clear(); m_newTraceName.Clear();
		if (file) m_fileName.Append(name); else m_newTraceName.Append(name);
		m_usingNamed = !file;
		bool ok = NewTrace(0, false);
		m_pendingTraceData.reset();
		return ok;
	}

	bool Visualizer::ToggleTracePin(StringView key)
	{
		auto* tab = FindTraceTab(key);
		if (!tab) return false;
		// Keep an owned key: callers can pass m_currentTraceKey, which changes on activation.
		TString releasedKey;
		if (tab->retained && (tab->finished || tab->file || !tab->live || (tab->key == m_currentTraceKey && m_traceView.finished))) releasedKey = tab->key;
		if (tab->retained) tab->retained.reset();
		else
		{
			if (tab->key == m_currentTraceKey) tab->retained = m_trace.RetainData(!tab->file && !m_traceView.finished);
			if (!tab->retained)
			{
				TraceReader reader(m_logger); TraceView view;
				auto clear = MakeGuard([&]() { view.Clear(); });
				bool ok = tab->file ? reader.ReadFile(view, tab->name.c_str(), true) : reader.StartReadNamed(view, tab->name.c_str(), true, true);
				if (!ok || view.version < TraceReadCompatibilityVersion || view.version > TraceVersion) return false;
				tab->retained = reader.RetainData(!tab->file);
			}
			if (!tab->retained) return false;
		}
		if (!releasedKey.empty())
		{
			RefreshTraceTabs(false);
			if (releasedKey == m_currentTraceKey)
			{
				Vector<TString> candidates;
				{ SCOPED_FUTEX(m_activeTracesLock, lock); candidates = m_activeTraces; }
				for (auto& name : candidates)
				{
					TString nextKey = TraceKey(name, false);
					if (nextKey == releasedKey) continue;
					// Explicit unpin overrides replay/menu holds. Validate the producer,
					// since a stale channel entry can already be finished or unavailable.
					if (ActivateTraceTab(nextKey, true)) { m_pendingAutoTraceKey.clear(); break; }
				}
			}
			if (releasedKey != m_currentTraceKey)
			{
				m_dismissedTraceKeys.push_back(releasedKey);
				for (auto it = m_traceTabs.begin(); it != m_traceTabs.end(); ++it)
					if (it->key == releasedKey) { m_traceTabs.erase(it); break; }
				m_traceButtons.clear(); m_traceMoreRect = {};
				m_traceButtonSelected = ~0u; m_tracePinSelected = false;
			}
		}
		RefreshTraceTabs(releasedKey.empty());
		Unselect(); RecalculateLayout(); Redraw(false);
		return true;
	}

	RECT Visualizer::GetTraceControlsRect() const
	{
		auto r = GetSummaryButtonRect(Button_Layers);
		int right = r.left - 6;
		if (!IsCompactView() && !IsActiveWorkView())
			right = m_clientWidth - 12 - VisualizerFlag_Count * 10 - Max(160, m_defaultFont.height * 12);
		right = Max(0, right);
		if (m_currentTraceKey.empty() && m_traceTabs.empty()) return {right, r.top, right, r.bottom};
		int side = Max(22, m_defaultFont.height + 10);
		int width = side;
		if (m_traceTabs.size() > 1)
		{
			// Share the existing primary row. Leave essential progress/error fields
			// room first; optional metrics yield before the canvas gains another row.
			bool twoLineSummary = IsCompactView() && GetSummaryPrimaryHeight() > m_summaryFont.height + 14;
			int reserved = Max(twoLineSummary ? 150 : 310, m_summaryFont.height * (twoLineSummary ? 12 : 24));
			int available = Max(side * 3 + 40, right - reserved);
			width = Min(int(m_traceTabs.size()) * 156, Min(Max(156, m_clientWidth / 3), available));
		}
		return {Max(0, right - width), r.top, right, r.bottom};
	}

	RECT Visualizer::GetTracePinRect() const
	{
		if (m_currentTraceKey.empty() || m_traceTabs.size() > 1) return {};
		return GetTraceControlsRect();
	}

	void Visualizer::PaintTracePin(PaintContext& context, RECT r, bool pinned, bool hovered)
	{
		if (hovered) context.FillRect(r, m_traceButtonSelectedBrush);
		context.SetPen(pinned ? m_cursorPen : hovered ? m_textPen : m_tracePinIdlePen);
		int x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2 - 6;
		if (pinned)
		{
			// A solid thumbtack, not a fill using the tab's own background color.
			context.FillRect({x - 4, y, x + 5, y + 2}, m_tracePinBrush);
			context.FillRect({x - 2, y + 2, x + 3, y + 6}, m_tracePinBrush);
			for (int row = 0; row < 3; ++row) context.FillRect({x - 3 - row, y + 6 + row, x + 4 + row, y + 7 + row}, m_tracePinBrush);
			context.Line(x, y + 8, x, y + 14);
			return;
		}
		context.Line(x - 4, y, x + 4, y);
		context.Line(x - 2, y, x - 2, y + 5); context.Line(x + 2, y, x + 2, y + 5);
		context.Line(x - 2, y + 5, x - 5, y + 8); context.Line(x + 2, y + 5, x + 5, y + 8);
		context.Line(x - 5, y + 8, x + 5, y + 8); context.Line(x, y + 8, x, y + 14);
	}

	void Visualizer::PaintTraceTabs(PaintContext& context)
	{
		m_traceButtons.clear(); m_traceMoreRect = {}; m_visibleTraceTabs = 0;
		if (m_traceTabs.size() <= 1)
		{
			if (auto* tab = FindTraceTab(m_currentTraceKey)) PaintTracePin(context, GetTracePinRect(), tab->retained != nullptr, m_buttonSelected == Button_TracePin);
			return;
		}
		auto area = GetTraceControlsRect();
		context.SetFont(m_defaultFont);
		int side = Max(22, m_defaultFont.height + 10);
		int available = Max(1, int(area.right - area.left));
		// Compress down to a status dot, ellipsis and pin before hiding any tabs.
		int minWidth = side + 22 + m_traceEllipsisWidth;
		u32 capacity = Max(1u, u32((available + 4) / (minWidth + 4)));
		bool overflow = m_traceTabs.size() > capacity;
		int moreWidth = Max(40, m_defaultFont.height * 3 + 8);
		if (overflow) available = Max(1, available - moreWidth - 4);
		capacity = Max(1u, Min(u32(m_traceTabs.size()), u32((available + 4) / (minWidth + 4))));
		m_firstTraceTab = Min(m_firstTraceTab, u32(m_traceTabs.size()) - capacity);
		// The chooser replaces manual paging: always keep the selected tab visible,
		// including after shrinking the window or enlarging the interface font.
		for (u32 i = 0; i < m_traceTabs.size(); ++i)
			if (m_traceTabs[i].key == m_currentTraceKey)
			{
				if (i < m_firstTraceTab) m_firstTraceTab = i;
				else if (i >= m_firstTraceTab + capacity) m_firstTraceTab = i - capacity + 1;
			}
		int width = Min(240, (available + 4) / int(capacity) - 4), x = area.left;
		for (u32 i = m_firstTraceTab; i < m_traceTabs.size() && m_visibleTraceTabs < capacity; ++i)
		{
			auto& tab = m_traceTabs[i];
			RECT r{x, area.top, x + width, area.bottom};
			RECT pin{Max(int(r.left), int(r.right) - side), r.top, r.right, r.bottom};
			bool current = tab.key == m_currentTraceKey, hover = m_traceButtonSelected == m_traceButtons.size();
			context.FillRect(r, current || hover ? m_traceButtonSelectedBrush : m_traceButtonBrush);
			context.SetTextColor(tab.errors || tab.incompatibleVersion ? m_textErrorColor : tab.live ? m_memColor : m_mutedColor);
			context.Text(r.left + 6, r.top + 3, TCV("\u2022"), &r);
			RECT label{r.left + 18, r.top, pin.left - 4, r.bottom};
			context.SetTextColor(current ? m_textColor : m_mutedColor);
			int labelWidth = Max(0, int(label.right - label.left));
			if (tab.labelWidth != labelWidth || tab.labelFontHeight != m_defaultFont.height)
			{
				tab.labelWidth = labelWidth; tab.labelFontHeight = m_defaultFont.height;
				tab.displayLabel = tab.label;
				if (context.GetTextSize(tab.label).cx > labelWidth)
				{
					u32 low = 0, high = u32(tab.label.size());
					while (low < high)
					{
						u32 count = (low + high + 1) / 2;
						TString candidate = tab.label.substr(0, count) + TC("...");
						if (context.GetTextSize(candidate).cx <= labelWidth) low = count;
						else high = count - 1;
					}
					tab.displayLabel = tab.label.substr(0, low) + TC("...");
				}
			}
			context.TextInBar(label.left, r, tab.displayLabel, &label);
			PaintTracePin(context, pin, tab.retained != nullptr, hover && m_tracePinSelected);
			if (current) { context.SetPen(m_cursorPen); context.Line(r.left + 4, r.bottom - 1, r.right - 4, r.bottom - 1); }
			m_traceButtons.push_back({r, i, pin});
			x += width + 4; ++m_visibleTraceTabs;
		}
		if (overflow)
		{
			m_traceMoreRect = {area.right - moreWidth, area.top, area.right, area.bottom};
			context.FillRect(m_traceMoreRect, m_buttonSelected == Button_TraceMore ? m_traceButtonSelectedBrush : m_traceButtonBrush);
			context.SetTextColor(m_textColor);
			StringBuffer<32> more; more.Append('+').AppendValue(u32(m_traceTabs.size()) - m_visibleTraceTabs);
			context.TextInBar(m_traceMoreRect.left + 7, m_traceMoreRect, more, &m_traceMoreRect);
		}
	}

	bool Visualizer::HitTestTraceControls(HitTestResult& result, POINT point)
	{
		auto inside = [&](RECT r) { return point.x >= r.left && point.x < r.right && point.y >= r.top && point.y < r.bottom; };
		if (inside(GetTracePinRect())) { result.buttonSelected = Button_TracePin; result.section = 0; return true; }
		if (inside(m_traceMoreRect)) { result.buttonSelected = Button_TraceMore; result.section = 0; return true; }
		for (u32 i = 0; i < m_traceButtons.size(); ++i)
			if (inside(m_traceButtons[i].rect))
			{
				result.traceButtonSelected = i; result.tracePinSelected = inside(m_traceButtons[i].pinRect); result.section = 0; return true;
			}
		return false;
	}

	bool Visualizer::GetIncompatibleTraceText(StringBufferBase& out) const
	{
		u32 count = 0, version = 0;
		for (auto& tab : m_traceTabs)
			if (tab.incompatibleVersion && tab.live) { ++count; version = tab.incompatibleVersion; }
		if (!count) return false;
		out.Appendf(TC("%u live trace%s use%s trace version %u; this UbaVisualizer reads %u to %u. Rebuild UbaVisualizer."),
			count, count == 1 ? TC("") : TC("s"), count == 1 ? TC("s") : TC(""), version, TraceReadCompatibilityVersion, TraceVersion);
		return true;
	}

	bool Visualizer::HandleTraceControl()
	{
		if (m_buttonSelected == Button_TracePin) { ToggleTracePin(m_currentTraceKey); return true; }
		if (m_traceButtonSelected >= m_traceButtons.size()) return false;
		TString key = m_traceTabs[m_traceButtons[m_traceButtonSelected].tabIndex].key;
		if (m_tracePinSelected) ToggleTracePin(key);
		else { m_pendingAutoTraceKey.clear(); ActivateTraceTab(key); }
		return true;
	}
}
