// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"

namespace uba
{
	bool Visualizer::IsTooltipSelectionHeld(const TooltipReport& report) const
	{
		return m_selectionPinned && m_tooltipInteractionReport == &report && (m_tooltipSelecting || m_tooltipSelectionStart != m_tooltipSelectionEnd);
	}

	void Visualizer::ClearTooltipInteraction()
	{
		m_tooltipDetailsRect = {};
		m_tooltipTextRuns.clear(); m_tooltipTextReport = nullptr;
		m_tooltipInteractionReport = nullptr;
		m_tooltipCaretWidths.clear();
		m_tooltipHoveredSource = nullptr; m_tooltipPressedSource = {};
		m_tooltipSelecting = m_tooltipSelectionMoved = false;
		m_tooltipScrollbarHovered = m_tooltipScrollbarPressed = m_tooltipScrollbarDragging = false;
		m_tooltipScrollbarTrack = {}; m_tooltipScrollbarThumb = {};
		m_tooltipScrollMax = m_tooltipScrollPage = m_tooltipScrollbarDragOffset = 0;
		m_tooltipSelectionStart = m_tooltipSelectionEnd = 0;
		m_tooltipScrollRemainder = 0;
	}

	int Visualizer::GetTooltipCaretWidth(PaintContext& context, StringView text, u32 offset, u32 length)
	{
		if (!length || !m_tooltipTextReport) return 0;
		length = Min(length, text.count);
		if (length < text.count)
		{
			if constexpr (sizeof(tchar) == 2)
			{
				if (u32(text.data[length]) >= 0xdc00 && u32(text.data[length]) <= 0xdfff) --length;
			}
			else while (length && (u8(text.data[length]) & 0xc0) == 0x80) --length;
		}
		u64 key = (u64(offset) << 32) | length;
		auto& widths = m_tooltipCaretWidths;
		auto found = widths.find(key);
		if (found != widths.end()) return found->second;
		int width = int(context.GetTextSize(StringView(text.data, Min(length, text.count))).cx);
		widths.emplace(key, width);
		return width;
	}

	u32 Visualizer::HitTooltipText(POINT point)
	{
		if (m_tooltipTextRuns.empty()) return 0;
		const TooltipTextRun* best = nullptr; int distance = INT_MAX, horizontalDistance = INT_MAX;
		for (auto& run : m_tooltipTextRuns)
		{
			int dy = point.y < run.rect.top ? run.rect.top - point.y : point.y >= run.rect.bottom ? point.y - run.rect.bottom + 1 : 0;
			int dx = point.x < run.rect.left ? run.rect.left - point.x : point.x >= run.rect.right ? point.x - run.rect.right + 1 : 0;
			if (dy < distance || (dy == distance && dx < horizontalDistance)) { distance = dy; horizontalDistance = dx; best = &run; }
		}
		if (!best) return 0;
		auto& run = *best;
		auto* context = m_backend.CreateContext(m_clientWidth, m_clientHeight);
		if (!context) return run.offset;
		context->SetFont(run.heading ? m_tooltipTitleFont : m_tooltipFont);
		u32 lo = 0, hi = run.text.count;
		int x = point.x - run.rect.left;
		while (lo < hi)
		{
			u32 mid = (lo + hi + 1) / 2;
			if (GetTooltipCaretWidth(*context, run.text, run.offset, mid) <= x) lo = mid; else hi = mid - 1;
		}
		if (lo < run.text.count)
		{
			int left = GetTooltipCaretWidth(*context, run.text, run.offset, lo);
			int right = GetTooltipCaretWidth(*context, run.text, run.offset, lo + 1);
			if (x - left > right - x) ++lo;
		}
		// Do not put the caret inside a UTF-16 surrogate or UTF-8 continuation.
		if (lo && lo < run.text.count)
		{
			if constexpr (sizeof(tchar) == 2)
			{
				if (u32(run.text.data[lo]) >= 0xdc00 && u32(run.text.data[lo]) <= 0xdfff) --lo;
			}
			else while (lo && (u8(run.text.data[lo]) & 0xc0) == 0x80) --lo;
		}
		m_backend.DeleteContext(context);
		return run.offset + lo;
	}

	bool Visualizer::BeginTooltipSelection(POINT point, bool extend)
	{
		if (HandleTooltipDetailsClick(point)) return true;
		if (!m_selectionPinned || !m_tooltipInteractionReport || point.x < m_tooltipBounds.left || point.x >= m_tooltipBounds.right || point.y < m_tooltipBounds.top || point.y >= m_tooltipBounds.bottom) return false;
		auto contains = [&](const RECT& rect) { return point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom; };
		if (contains(m_tooltipScrollbarTrack))
		{
			m_tooltipScrollbarPressed = true;
			m_tooltipScrollbarHovered = true;
			m_tooltipScrollbarDragging = contains(m_tooltipScrollbarThumb);
			if (m_tooltipScrollbarDragging)
				m_tooltipScrollbarDragOffset = point.y - m_tooltipScrollbarThumb.top;
			else
				m_tooltipScroll = Min(m_tooltipScrollMax, Max(0, m_tooltipScroll + (point.y < m_tooltipScrollbarThumb.top ? -m_tooltipScrollPage : m_tooltipScrollPage)));
			Redraw(false);
			return true;
		}
		if (!m_tooltipTextReport) return true; // Loading: scrolling works, partial text cannot be selected/copied.
		u32 offset = HitTooltipText(point);
		if (!extend) m_tooltipSelectionStart = offset;
		m_tooltipSelectionEnd = offset;
		m_tooltipSelecting = true; m_tooltipSelectionMoved = extend;
		m_tooltipPressPoint = point;
		m_tooltipPressedSource = {};
		if (!extend) if (auto* source = GetTooltipSourceLink(point)) m_tooltipPressedSource = *source;
		Redraw(false);
		return true;
	}

	bool Visualizer::UpdateTooltipInteraction(POINT point)
	{
		auto contains = [&](const RECT& rect) { return point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom; };
		bool scrollbarHovered = m_selectionPinned && (contains(m_tooltipScrollbarTrack) || m_tooltipScrollbarDragging);
		const auto* hovered = scrollbarHovered ? nullptr : GetTooltipSourceLink(point);
		bool changed = hovered != m_tooltipHoveredSource;
		m_tooltipHoveredSource = hovered;
		changed |= scrollbarHovered != m_tooltipScrollbarHovered;
		m_tooltipScrollbarHovered = scrollbarHovered;
		if (m_tooltipScrollbarDragging)
		{
			const int thumbHeight = m_tooltipScrollbarThumb.bottom - m_tooltipScrollbarThumb.top;
			const int travel = m_tooltipScrollbarTrack.bottom - m_tooltipScrollbarTrack.top - thumbHeight;
			const int thumbTop = Min(m_tooltipScrollbarTrack.top + travel, Max(m_tooltipScrollbarTrack.top, point.y - m_tooltipScrollbarDragOffset));
			const int scroll = travel ? int((u64(thumbTop - m_tooltipScrollbarTrack.top) * u64(m_tooltipScrollMax) + u64(travel / 2)) / u64(travel)) : 0;
			changed |= scroll != m_tooltipScroll;
			m_tooltipScroll = scroll;
		}
		if (m_tooltipSelecting && m_tooltipTextReport)
		{
			if (point.x < m_tooltipPressPoint.x - 3 || point.x > m_tooltipPressPoint.x + 3 || point.y < m_tooltipPressPoint.y - 3 || point.y > m_tooltipPressPoint.y + 3) m_tooltipSelectionMoved = true;
			if (m_tooltipSelectionMoved)
			{
				u32 offset = HitTooltipText(point);
				changed |= offset != m_tooltipSelectionEnd;
				m_tooltipSelectionEnd = offset;
			}
		}
		return changed;
	}

	bool Visualizer::EndTooltipSelection(POINT point)
	{
		if (m_tooltipScrollbarPressed)
		{
			UpdateTooltipInteraction(point);
			m_tooltipScrollbarPressed = m_tooltipScrollbarDragging = false;
			Redraw(false);
			return true;
		}
		if (!m_tooltipSelecting) return false;
		UpdateTooltipInteraction(point);
		m_tooltipSelecting = false;
		const auto* source = GetTooltipSourceLink(point);
		if (!m_tooltipSelectionMoved && source && !m_tooltipPressedSource.path.empty() && source->path == m_tooltipPressedSource.path && source->line == m_tooltipPressedSource.line && source->column == m_tooltipPressedSource.column)
			HandlePinnedTooltipClick(point);
		m_tooltipPressedSource = {};
		Redraw(false);
		return true;
	}

	bool Visualizer::SelectAllTooltipText()
	{
		if (!m_selectionPinned || !m_tooltipTextReport) return false;
		m_tooltipSelectionStart = 0; m_tooltipSelectionEnd = u32(m_tooltipTextReport->copyText.size());
		Redraw(false);
		return true;
	}

	void Visualizer::UpdateTooltipCopyText(TooltipReport& report, bool remapDuration)
	{
		u32 oldBegin = 0, oldEnd = 0;
		if (remapDuration)
		{
			oldBegin = report.layoutRows[report.durationRow].copyValueOffsets[0];
			oldEnd = oldBegin + u32(report.copyDuration.size());
		}
		report.copyText.clear();
		auto columnCount = [](const TooltipReport::Row& row) -> u32 {
			return row.kind == TooltipReport::Pair ? 1 : row.kind == TooltipReport::Stat ? (!row.bytes.empty() ? 3 : !row.time.empty() ? 2 : !row.value.empty() ? 1 : 0) : 0;
		};
		// TString grows to the exact requested capacity. Reserve the complete report
		// once so each append does not allocate and copy all preceding diagnostics.
		size_t copySize = 0;
		for (size_t i = 0; i < report.rows.size(); ++i)
		{
			auto& row = report.rows[i];
			if (i && !row.copyContinuation) copySize += row.copyBlankLineBefore ? 4 : 2;
			copySize += size_t(row.indent) * 2 + row.label.size();
			StringView values[] = {row.value, row.time, row.bytes};
			u32 columns = columnCount(row);
			for (u32 c = 0; c < columns; ++c) copySize += 1 + values[c].count;
		}
		report.copyText.reserve(copySize);
		for (size_t i = 0; i < report.rows.size(); ++i)
		{
			auto& row = report.rows[i]; auto& layout = report.layoutRows[i];
			if (i && !row.copyContinuation)
			{
				report.copyText += TC("\r\n");
				if (row.copyBlankLineBefore) report.copyText += TC("\r\n");
			}
			for (u32 indent = 0; indent < row.indent; ++indent) report.copyText += TC("  ");
			layout.copyOffset = u32(report.copyText.size());
			report.copyText += row.label;
			StringView values[] = {row.value, row.time, row.bytes};
			u32 columns = columnCount(row);
			for (u32 c = 0; c < columns; ++c)
			{
				report.copyText += '\t';
				layout.copyValueOffsets[c] = u32(report.copyText.size());
				report.copyText.append(values[c].data, values[c].count);
			}
		}
		if (report.durationRow >= 0)
		{
			report.copyDuration = report.rows[report.durationRow].value;
			if (remapDuration)
			{
				u32 newEnd = oldBegin + u32(report.copyDuration.size());
				auto remap = [&](u32& offset) { offset = offset <= oldBegin ? offset : offset >= oldEnd ? offset - oldEnd + newEnd : Min(offset, newEnd); };
				remap(m_tooltipSelectionStart); remap(m_tooltipSelectionEnd);
				// Text after Duration may have shifted; its cached prefixes use logical offsets.
				m_tooltipCaretWidths.clear();
			}
		}
	}

	TString Visualizer::GetTooltipCopyText(bool all) const
	{
		if (!m_selectionPinned || !m_tooltipTextReport) return {};
		auto& text = m_tooltipTextReport->copyText;
		u32 begin = all ? 0 : Min(m_tooltipSelectionStart, m_tooltipSelectionEnd);
		u32 end = all ? u32(text.size()) : Max(m_tooltipSelectionStart, m_tooltipSelectionEnd);
		begin = Min(begin, u32(text.size())); end = Min(end, u32(text.size()));
		return text.substr(begin, end - begin);
	}
}
