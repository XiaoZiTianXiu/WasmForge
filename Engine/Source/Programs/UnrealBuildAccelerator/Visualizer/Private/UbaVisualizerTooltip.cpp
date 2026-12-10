// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"
#include <algorithm>

namespace uba
{
	bool Visualizer::LayoutErrorReport(PaintContext& context, TooltipReport& report)
	{
		auto size = context.GetClientSize();
		const int available = Max(1, int(size.cx) - 16);
		const int line = m_tooltipFont.height + 3, headingLine = m_tooltipTitleFont.height + 1;
		const int errorPadding = Max(8, line / 3), errorGap = Max(10, line / 2);
		auto& progress = report.layoutProgress;
		if (!report.layoutWidth || report.layoutAvailableWidth != available || report.layoutFontHeight != m_tooltipFont.height)
		{
			progress = {}; progress.pending = true;
			// Error cards contain prose, not numeric columns. Choose their bounded
			// width without first shaping every (potentially enormous) diagnostic.
			report.layoutWidth = Min(available, report.maxWidth ? report.maxWidth : Max(320, int(size.cx) * 85 / 100));
			report.layoutAvailableWidth = available; report.layoutFontHeight = m_tooltipFont.height;
			report.layoutHeight = 0;
			report.layoutRows.clear();
			report.tops.clear();
			report.copyText.clear();
			m_tooltipCaretWidths.clear();
		}
		// Parsing appends rows between paints. Preserve every completed layout and
		// lay out the available prefix instead of waiting for the whole build's log.
		report.layoutRows.resize(report.rows.size());
		progress.pending = report.buildProgress.pending || progress.row < report.rows.size();
		if (!progress.pending) return true;

		const int inner = Max(1, report.layoutWidth - 24);
		const u64 deadline = GetTime() + MsToTime(4);
		u32 work = 0;
		// Both limits matter: a fast/fake text backend must also yield, while
		// DirectWrite can exhaust the time budget well before the operation budget.
		auto exhausted = [&]() { return work >= 512 || GetTime() >= deadline; };
		auto measure = [&](StringView text) { ++work; return int(context.GetTextSize(text).cx); };
		while (progress.row < report.rows.size())
		{
			if (exhausted()) return false;
			auto& row = report.rows[progress.row];
			auto& layout = report.layoutRows[progress.row];
			UBA_ASSERT(row.kind != TooltipReport::Pair && row.kind != TooltipReport::Stat);
			if (!progress.rowStarted)
			{
				layout.errorHeading = progress.error < report.errorGroups.size() && report.errorGroups[progress.error].firstRow == progress.row;
				// Keep padding after the last visible row of a partial error. Remove
				// that padding when another row in the same error becomes available.
				progress.top = report.layoutHeight + (layout.errorHeading ? errorGap + errorPadding : progress.error ? -errorPadding : 0);
				progress.rowStarted = true;
			}
			if (!progress.copying)
			{
				bool heading = row.kind == TooltipReport::Title || row.kind == TooltipReport::Section;
				context.SetFont(heading ? m_tooltipTitleFont : m_tooltipFont);
				if (row.kind != TooltipReport::Spacer && progress.offset < row.label.size())
				{
					// Resume even within one huge row. Never hand a full diagnostic
					// to DirectWrite, nor scan the entire suffix before yielding.
					const u32 offset = progress.offset;
					u32 end = offset;
					while (end < row.label.size() && end - offset < 512 && row.label[end] != '\r' && row.label[end] != '\n') ++end;
					end = offset + TooltipTextBoundary(row.label.data() + offset, u32(row.label.size() - offset), end - offset);
					u32 lo = 0, hi = Min(64u, end - offset);
					while (hi)
					{
						u32 prefix = TooltipTextBoundary(row.label.data() + offset, end - offset, hi);
						if (prefix && measure(StringView(row.label.data() + offset, prefix)) > inner) break;
						lo = hi;
						if (hi == end - offset) break;
						hi += Min(hi, end - offset - hi);
					}
					while (lo < hi)
					{
						u32 mid = (lo + hi + 1) / 2;
						u32 prefix = TooltipTextBoundary(row.label.data() + offset, end - offset, mid);
						if (!prefix || measure(StringView(row.label.data() + offset, prefix)) <= inner) lo = mid; else hi = mid - 1;
					}
					u32 length = TooltipTextBoundary(row.label.data() + offset, end - offset, lo);
					if (!length && end != offset)
					{
						length = 1;
						while (length < end - offset && !TooltipTextBoundary(row.label.data() + offset, end - offset, length)) ++length;
					}
					if (length < end - offset)
						for (u32 at = length; at > length / 2; --at)
						{
							tchar c = row.label[offset + at - 1];
							if (c == ' ' || c == '\t' || c == '/' || c == '\\') { length = at; break; }
						}
					layout.labelOffsets.push_back(offset);
					layout.label.push_back(row.label.substr(offset, length));
					if (row.kind == TooltipReport::SourceLink)
						layout.linkWidths.push_back(measure(layout.label.back()));
					progress.offset += length;
					if (progress.offset < row.label.size() && row.label[progress.offset] == '\r')
					{
						++progress.offset;
						if (progress.offset < row.label.size() && row.label[progress.offset] == '\n') ++progress.offset;
					}
					else if (progress.offset < row.label.size() && row.label[progress.offset] == '\n') ++progress.offset;
					++work;
					if (progress.offset != row.label.size()) continue;
				}
				// Copy a row before publishing it for drawing/hit testing. Grow
				// geometrically; TString otherwise copies the entire prefix on append.
				size_t required = report.copyText.size() + row.label.size() + size_t(row.indent) * 2 + 4;
				if (required > progress.copyCapacity)
				{
					progress.copyCapacity = Max(required, Max(size_t(4096), progress.copyCapacity * 2));
					report.copyText.reserve(progress.copyCapacity);
				}
				if (progress.row && !row.copyContinuation)
				{
					report.copyText += TC("\r\n");
					if (row.copyBlankLineBefore) report.copyText += TC("\r\n");
				}
				for (u32 i = 0; i < row.indent; ++i) report.copyText += TC("  ");
				layout.copyOffset = u32(report.copyText.size());
				progress.copying = true; progress.offset = 0;
			}
			u32 count = u32(Min(TString::size_type(4096), row.label.size() - progress.offset));
			report.copyText.append(row.label.data() + progress.offset, count);
			progress.offset += count; ++work;
			if (progress.offset != row.label.size()) continue;
			if (layout.errorHeading) report.errorGroups[progress.error++].top = progress.top - errorPadding;
			report.tops.push_back(progress.top);
			bool heading = row.kind == TooltipReport::Title || row.kind == TooltipReport::Section;
			report.layoutHeight = progress.top + (row.kind == TooltipReport::Spacer ? Max(3, line / 3) :
				Max(1, int(layout.label.size())) * (heading ? headingLine : line) +
				(row.kind == TooltipReport::Title ? 4 : row.kind == TooltipReport::Section && !layout.errorHeading ? 12 : 0));
			if (progress.error)
			{
				report.layoutHeight += errorPadding;
				report.errorGroups[progress.error - 1].bottom = report.layoutHeight;
			}
			++progress.row; progress.offset = 0; progress.rowStarted = false; progress.copying = false;
		}
		progress.pending = report.buildProgress.pending;
		return !progress.pending;
	}

	void Visualizer::PaintTooltipReport(PaintContext& context, TooltipReport& report)
	{
		m_tooltipDetailsRect = {};
		bool preserveSelection = m_selectionPinned && m_tooltipInteractionReport == &report;
		m_tooltipSourceLinks.clear();
		m_tooltipTextRuns.clear();
		m_tooltipScrollbarTrack = {}; m_tooltipScrollbarThumb = {};
		m_tooltipScrollMax = m_tooltipScrollPage = 0;
		if (m_tooltipInteractionReport != &report) ClearTooltipInteraction();
		m_tooltipTextReport = m_tooltipInteractionReport = &report;
		const auto size = context.GetClientSize();
		const int line = m_tooltipFont.height + (report.diagnosticLayout ? 3 : 1);
		const int headingLine = m_tooltipTitleFont.height + 1, padding = report.diagnosticLayout ? 12 : 8, gap = 10;
		const int labelGap = Max(18, m_tooltipFont.height + 3), numberGap = Max(16, m_tooltipFont.height);
		const int sectionGap = report.diagnosticLayout ? 12 : 6;
		const int availableWidth = Max(1, int(size.cx) - 16);
		POINT cursor = m_selectionPinned ? m_tooltipAnchor : context.GetCursorClientPos();
		const int hoverTop = Max(8, int(cursor.y) + 16);
		const int hoverSpace = int(size.cy) - 8 - hoverTop;
		auto hideHover = [&]()
		{
			ClearTooltipInteraction();
			m_tooltipBounds = {};
			m_tooltipLayoutPending = false;
			context.SetFont(m_defaultFont); context.SetTextColor(m_textColor);
		};
		// A transient card must never move upward over the item being hovered.
		// If even one line cannot fit below the hover point, wait for another
		// hover/pin action rather than painting over the pointer or spinning paints.
		if (!m_selectionPinned && hoverSpace < padding * 2 + Max(line, headingLine))
		{
			hideHover();
			return;
		}
		bool preparing = report.incrementalLayout && !LayoutErrorReport(context, report);
		if (preparing)
		{
			m_tooltipLayoutPending = true;
			m_tooltipTextReport = nullptr; // Never copy a partial report as if it were complete.
		}
		if (preparing && report.tops.empty())
		{
			m_tooltipLayoutPending = true;
			// Do not expose partial copy text or hit-test offsets. Keep the card's
			// anchor/bounds alive so hovering or pinning it survives preparation.
			m_tooltipTextReport = nullptr;
			int width = report.layoutWidth ? report.layoutWidth : Min(availableWidth, Max(320, int(size.cx) * 85 / 100));
			int height = line * 2 + padding * 2;
			if (!m_selectionPinned && height > hoverSpace) { hideHover(); return; }
			int x = cursor.x + 14, y = cursor.y + 16;
			if (x + width > size.cx - 8) x = cursor.x - width - 14;
			x = Max(8, Min(x, int(size.cx) - width - 8));
			y = m_selectionPinned ? Max(8, Min(y, int(size.cy) - height - 8)) : hoverTop;
			m_tooltipBounds = {x, y, x + width, y + height};
			context.FillRect(m_tooltipBounds, m_tooltipBackgroundBrush);
			context.SetPen(m_selectionPinned ? m_cursorPen : m_separatorPen);
			context.Rectangle(x, y, x + width, y + height);
			context.SetFont(m_tooltipFont); context.SetTextColor(m_textColor);
			context.Text(x + padding, y + padding, TCV("Preparing diagnostics..."), &m_tooltipBounds);
			context.SetTextColor(m_mutedColor);
			context.Text(x + padding, y + padding + line, TCV("Esc to close"), &m_tooltipBounds);
			context.SetFont(m_defaultFont); context.SetTextColor(m_textColor);
			return;
		}
		if (!report.incrementalLayout && (!report.layoutWidth || report.layoutAvailableWidth != availableWidth || report.layoutFontHeight != m_tooltipFont.height))
		{
			if (!preserveSelection) ClearTooltipInteraction();
			else { m_tooltipTextRuns.clear(); m_tooltipCaretWidths.clear(); }
			m_tooltipTextReport = m_tooltipInteractionReport = &report;
			report.copyText.clear();
			report.layoutRows.clear(); report.layoutRows.resize(report.rows.size());
			report.tops.clear(); report.layoutHeight = 0;
			for (auto& width : report.statWidths) width = 0;
			int contentWidth = 0;
			int detailLabels = 0, detailValues = 0;
			bool inSection = false, hasStats = false;
			// Measure once per report/font/viewport change. Keep identity/prose pairs
			// compact; detail sections share one label rail and count/time/bytes columns.
			for (size_t i = 0; i < report.rows.size();)
			{
				auto& row = report.rows[i];
				if (row.kind == TooltipReport::Section) inSection = true;
				context.SetFont(row.kind == TooltipReport::Title || row.kind == TooltipReport::Section ? m_tooltipTitleFont : m_tooltipFont);
				if (row.kind == TooltipReport::Pair)
				{
					size_t begin = i; int labels = 0, values = 0;
					for (; i < report.rows.size() && report.rows[i].kind == TooltipReport::Pair; ++i)
					{
						auto& pair = report.rows[i];
						labels = Max(labels, int(context.GetTextSize(pair.label).cx) + int(pair.indent) * gap + (pair.marker != ~0u ? 12 : 0));
						values = Max(values, int(context.GetTextSize(pair.value).cx));
						// Duration changes during live hover, but must not reflow the report every tick.
						if (int(i) == report.durationRow) values = Max(values, int(context.GetTextSize(TCV("999h 59m 59s")).cx));
					}
					bool detail = inSection && !report.wrapAtWords && !report.diagnosticLayout;
					for (size_t j = begin; j < i; ++j)
					{
						report.layoutRows[j].valueOffset = labels + labelGap;
						report.layoutRows[j].pairValueWidth = values;
						report.layoutRows[j].alignWithStats = detail;
					}
					if (detail) { detailLabels = Max(detailLabels, labels); detailValues = Max(detailValues, values); }
					contentWidth = Max(contentWidth, labels + labelGap + values);
					continue;
				}
				if (row.kind == TooltipReport::Stat)
				{
					hasStats = true;
					report.statWidths[0] = Max(report.statWidths[0], int(context.GetTextSize(row.label).cx) + int(row.indent) * gap);
					StringView numbers[] = {row.value, row.time, row.bytes};
					for (int c = 0; c != 3; ++c)
					{
						int width = numbers[c].count ? int(context.GetTextSize(numbers[c]).cx) : 0;
						report.layoutRows[i].numberWidths[c] = width;
						report.statWidths[c + 1] = Max(report.statWidths[c + 1], width);
					}
				}
				else if (row.kind != TooltipReport::Spacer && (row.kind != TooltipReport::Note || report.diagnosticLayout)) contentWidth = Max(contentWidth, int(context.GetTextSize(row.label).cx));
				++i;
			}
			int numericWidth = 0;
			for (int c = 1; c != 4; ++c) if (report.statWidths[c]) numericWidth += (numericWidth ? numberGap : labelGap) + report.statWidths[c];
			if (hasStats)
			{
				report.statWidths[0] = Max(report.statWidths[0], detailLabels);
				if (detailValues) contentWidth = Max(contentWidth, report.statWidths[0] + labelGap + detailValues);
			}
			contentWidth = Max(contentWidth, report.statWidths[0] + numericWidth);
			// Leave an obvious dismissal gutter around large diagnostic cards. Their
			// scrollbar provides the remaining space instead of covering the window.
			int widthLimit = report.diagnosticLayout ? Min(availableWidth, Max(320, int(size.cx) * 85 / 100)) : Max(480, m_tooltipFont.height * 28);
			if (report.maxWidth) widthLimit = report.maxWidth;
			int width = Min(availableWidth, Min(Max(180, contentWidth + 2 * padding), widthLimit));
			int inner = Max(1, width - padding * 2);
			report.statWidths[0] = Max(1, Min(report.statWidths[0], inner - numericWidth));
			auto wrap = [&](const TString& text, Vector<TString>& lines, Vector<u32>& offsets, int wrapWidth, bool preferWordBoundary = false)
			{
				u32 end = 0;
				for (u32 offset = 0; offset < text.size();)
				{
					offsets.push_back(offset);
					if (end <= offset)
					{
						end = offset;
						while (end < text.size() && text[end] != '\n' && text[end] != '\r') ++end;
					}
					// Bound measurements by the width of a visible line, even when a
					// diagnostic contains thousands of characters without a newline.
					u32 lo = 0, hi = Min(64u, end - offset);
					while (hi)
					{
						u32 prefix = TooltipTextBoundary(text.data() + offset, end - offset, hi);
						if (prefix && context.GetTextSize(StringView(text.data() + offset, prefix)).cx > wrapWidth) break;
						lo = hi;
						if (hi == end - offset) break;
						hi += Min(hi, end - offset - hi);
					}
					while (lo < hi)
					{
						u32 mid = (lo + hi + 1) / 2;
						u32 prefix = TooltipTextBoundary(text.data() + offset, end - offset, mid);
						if (!prefix || context.GetTextSize(StringView(text.data() + offset, prefix)).cx <= wrapWidth) lo = mid; else hi = mid - 1;
					}
					if (end == offset) lines.emplace_back();
					else
					{
						u32 length = TooltipTextBoundary(text.data() + offset, end - offset, lo);
						if (!length)
						{
							length = 1;
							while (length < end - offset && TooltipTextBoundary(text.data() + offset, end - offset, length) == 0) ++length;
						}
						// Prefer word/directory boundaries without wasting most of a line on
						// long filenames. Preserve every character, including source indentation.
						if ((report.diagnosticLayout || report.wrapAtWords || preferWordBoundary) && length < end - offset)
							for (u32 at = length; at > length / 2; --at)
							{
								tchar c = text[offset + at - 1];
								if (c == ' ' || c == '\t' || c == '/' || c == '\\') { length = at; break; }
							}
						lines.push_back(text.substr(offset, length)); offset += length;
					}
					if (offset == end && offset < text.size()) { if (text[offset++] == '\r' && offset < text.size() && text[offset] == '\n') ++offset; }
				}
			};
			const int errorPadding = Max(8, line / 3), errorGap = Max(10, line / 2);
			size_t errorIndex = 0;
			for (size_t i = 0; i < report.rows.size(); ++i)
			{
				auto& row = report.rows[i]; auto& layout = report.layoutRows[i];
				auto* error = errorIndex < report.errorGroups.size() ? &report.errorGroups[errorIndex] : nullptr;
				if (error && error->firstRow == i)
				{
					report.layoutHeight += errorGap;
					error->top = report.layoutHeight;
					report.layoutHeight += errorPadding;
					layout.errorHeading = true;
				}
				report.tops.push_back(report.layoutHeight);
				context.SetFont(row.kind == TooltipReport::Title || row.kind == TooltipReport::Section ? m_tooltipTitleFont : m_tooltipFont);
				if (row.kind == TooltipReport::Title || row.kind == TooltipReport::Text || row.kind == TooltipReport::Note || row.kind == TooltipReport::Section || row.kind == TooltipReport::SourceLink || row.kind == TooltipReport::Details)
				{
					wrap(row.label, layout.label, layout.labelOffsets, row.kind == TooltipReport::Details ? Max(1, inner - 20) : inner, row.kind == TooltipReport::Note);
					if (row.kind == TooltipReport::SourceLink)
						for (auto& part : layout.label) layout.linkWidths.push_back(int(context.GetTextSize(part).cx));
					bool heading = row.kind == TooltipReport::Title || row.kind == TooltipReport::Section;
					report.layoutHeight += Max(1, int(layout.label.size())) * (heading ? headingLine : line) + (row.kind == TooltipReport::Title ? 4 : row.kind == TooltipReport::Section && !layout.errorHeading ? sectionGap : 0);
				}
				else if (row.kind == TooltipReport::Pair)
				{
					if (layout.alignWithStats && hasStats) layout.valueOffset = report.statWidths[0] + labelGap;
					else layout.valueOffset = Min(layout.valueOffset, Max(labelGap + 1, inner - Min(layout.pairValueWidth, inner / 2)));
					wrap(row.label, layout.label, layout.labelOffsets, Max(1, layout.valueOffset - labelGap - int(row.indent) * gap - (row.marker != ~0u ? 12 : 0)));
					if (int(i) != report.durationRow) wrap(row.value, layout.value, layout.valueOffsets, Max(1, inner - layout.valueOffset));
					report.layoutHeight += Max(1, Max(int(layout.label.size()), int(layout.value.size()))) * line;
				}
				else if (row.kind == TooltipReport::Stat)
				{
					wrap(row.label, layout.label, layout.labelOffsets, Max(1, report.statWidths[0] - int(row.indent) * gap));
					report.layoutHeight += Max(1, int(layout.label.size())) * line;
				}
				else report.layoutHeight += row.kind == TooltipReport::Spacer ? Max(3, line / 3) : headingLine + 6;
				if (error && error->endRow == i + 1)
				{
					report.layoutHeight += errorPadding;
					error->bottom = report.layoutHeight;
					++errorIndex;
				}
			}
			report.layoutWidth = width; report.layoutAvailableWidth = availableWidth; report.layoutFontHeight = m_tooltipFont.height;
			UpdateTooltipCopyText(report, false);
			if (preserveSelection)
			{
				m_tooltipSelectionStart = Min(m_tooltipSelectionStart, u32(report.copyText.size()));
				m_tooltipSelectionEnd = Min(m_tooltipSelectionEnd, u32(report.copyText.size()));
			}
		}
		else if (report.durationRow >= 0 && report.copyDuration != report.rows[report.durationRow].value)
			UpdateTooltipCopyText(report, true);
		int width = report.layoutWidth;
		int maxBody = Max(1, int(size.cy) - padding * 2 - line - 4 - 16);
		if (report.diagnosticLayout) maxBody = Min(maxBody, Max(line * 6, int(size.cy) * 78 / 100));
		if (!m_selectionPinned) maxBody = Min(maxBody, hoverSpace - padding * 2);
		bool footer = preparing || report.layoutHeight > maxBody || m_selectionPinned || report.interactive;
		if (!m_selectionPinned && footer) maxBody = Min(maxBody, hoverSpace - padding * 2 - line - 4);
		if (!m_selectionPinned && maxBody < Min(report.layoutHeight, Max(line, headingLine)))
		{
			hideHover();
			return;
		}
		int bodyHeight = Min(report.layoutHeight, maxBody);
		int height = bodyHeight + padding * 2 + (footer ? line + 4 : 0);
		if (!m_selectionPinned) m_tooltipAnchor = cursor;
		int x = cursor.x + 14, y = cursor.y + 16;
		if (x + width > size.cx - 8) x = cursor.x - width - 14;
		x = Max(8, Min(x, int(size.cx) - width - 8));
		y = m_selectionPinned ? Max(8, Min(y, int(size.cy) - height - 8)) : hoverTop;
		RECT bounds{x, y, x + width, y + height};
		m_tooltipBounds = bounds;
		context.FillRect(bounds, m_tooltipBackgroundBrush);
		// Pinning is an immediate visual state change, without animation timers or
		// invalidating the cached report layout. Reuse the theme-aware cursor accent.
		context.SetPen(m_selectionPinned ? m_cursorPen : m_separatorPen);
		context.Rectangle(bounds.left, bounds.top, bounds.right, bounds.bottom);
		RECT clip{x + padding, y + padding, x + width - padding, y + padding + bodyHeight};
		m_tooltipScrollMax = Max(0, report.layoutHeight - bodyHeight);
		m_tooltipScrollPage = bodyHeight;
		m_tooltipScroll = Min(Max(0, m_tooltipScroll), m_tooltipScrollMax);
		if (m_selectionPinned && m_tooltipScrollMax)
		{
			const int trackRight = bounds.right - 3;
			m_tooltipScrollbarTrack = {trackRight - 5, clip.top, trackRight, clip.bottom};
			const int trackHeight = m_tooltipScrollbarTrack.bottom - m_tooltipScrollbarTrack.top;
			const int thumbHeight = Min(trackHeight, Max(Max(16, m_tooltipFont.height), int(u64(trackHeight) * u64(bodyHeight) / u64(report.layoutHeight))));
			const int travel = trackHeight - thumbHeight;
			const int thumbTop = m_tooltipScrollbarTrack.top + (travel ? int(u64(travel) * u64(m_tooltipScroll) / u64(m_tooltipScrollMax)) : 0);
			m_tooltipScrollbarThumb = {m_tooltipScrollbarTrack.left, thumbTop, m_tooltipScrollbarTrack.right, thumbTop + thumbHeight};
		}
		else
		{
			m_tooltipScrollbarHovered = m_tooltipScrollbarPressed = m_tooltipScrollbarDragging = false;
		}
		// One solid fill per visible error, using cached bounds. Keep the title,
		// footer and inter-error gutters neutral. Red identifies errors, not row order.
		auto errorEnd = report.incrementalLayout ? report.errorGroups.begin() + report.layoutProgress.error : report.errorGroups.end();
		auto firstError = std::upper_bound(report.errorGroups.begin(), errorEnd, m_tooltipScroll,
			[](int scroll, const TooltipReport::ErrorGroup& error) { return scroll < error.bottom; });
		for (auto it = firstError; it != errorEnd; ++it)
		{
			auto& error = *it;
			if (error.top >= m_tooltipScroll + bodyHeight) break;
			int top = Max(int(clip.top), int(clip.top) + error.top - m_tooltipScroll);
			int bottom = Min(int(clip.bottom), int(clip.top) + error.bottom - m_tooltipScroll);
			if (bottom > top) context.FillRect({x + padding / 2, top, x + width - padding / 2, bottom}, m_errorGroupBrush);
		}
		context.PushClip(clip);
		context.SetFont(m_tooltipFont);
		auto draw = [&](StringView text, int left, int right, int top, COLORREF color, int textWidth = -1, u32 copyOffset = ~0u)
		{
			RECT cell{left, top, right, top + Max(line, context.GetFont().height)};
			if (right <= left) return;
			context.SetTextColor(color);
			int tx = textWidth >= 0 ? Max(left, right - textWidth) : left;
			if (copyOffset != ~0u && text.count && m_selectionPinned && !preparing)
			{
				RECT hit{tx, Max(top, int(clip.top)), right, Min(int(cell.bottom), int(clip.bottom))};
				if (hit.bottom > hit.top) m_tooltipTextRuns.push_back({text, hit, copyOffset, context.GetFont().handle == m_tooltipTitleFont.handle});
				u32 begin = Max(copyOffset, Min(m_tooltipSelectionStart, m_tooltipSelectionEnd));
				u32 end = Min(copyOffset + text.count, Max(m_tooltipSelectionStart, m_tooltipSelectionEnd));
				if (end > begin)
				{
					int startX = tx + GetTooltipCaretWidth(context, text, copyOffset, begin - copyOffset);
					int endX = tx + GetTooltipCaretWidth(context, text, copyOffset, end - copyOffset);
					context.FillRect({startX, top, Min(endX, right), cell.bottom}, m_traceButtonSelectedBrush);
				}
			}
			context.Text(tx, top, text, &cell);
		};
		auto firstVisiblePart = [&](int& top, int lineHeight, size_t count) {
			size_t first = Min(count, size_t(Max(0, int(clip.top) - top) / lineHeight));
			top += int(first) * lineHeight;
			return first;
		};
		// Cached row tops are sorted. Scrolling should only visit visible rows
		// and wrapped parts, independent of the number of errors in the report.
		auto firstRow = std::upper_bound(report.tops.begin(), report.tops.end(), m_tooltipScroll);
		size_t rowBegin = firstRow == report.tops.begin() ? 0 : size_t(firstRow - report.tops.begin() - 1);
		for (size_t i = rowBegin; i < report.tops.size(); ++i)
		{
			auto& row = report.rows[i];
			auto& layout = report.layoutRows[i];
			int top = clip.top + report.tops[i] - m_tooltipScroll;
			int bottom = clip.top + (i + 1 < report.tops.size() ? report.tops[i+1] : report.layoutHeight) - m_tooltipScroll;
			if (top >= clip.bottom) break;
			if (bottom <= clip.top || row.kind == TooltipReport::Spacer) continue;
			context.SetFont(row.kind == TooltipReport::Title || row.kind == TooltipReport::Section ? m_tooltipTitleFont : m_tooltipFont);
			// Error-list blocks already use a red background. Keep their text
			// high-contrast; severity colors belong on the neutral process-log card.
			bool severityColors = report.errorGroups.empty();
			COLORREF rowColor = severityColors && row.severity == LogEntryType_Error ? m_textErrorColor : severityColors && row.severity == LogEntryType_Warning ? m_textWarningColor : row.kind == TooltipReport::Note ? m_mutedColor : m_textColor;
			if (row.kind == TooltipReport::Details)
			{
				m_tooltipDetailsRect = {clip.left, Max(top, int(clip.top)), clip.right, Min(top + line, int(clip.bottom))};
				int cx = clip.left + 6, cy = top + line / 2;
				context.SetPen(m_textPen);
				if (report.detailsExpanded) { context.Line(cx - 3, cy - 2, cx, cy + 1); context.Line(cx, cy + 1, cx + 3, cy - 2); }
				else { context.Line(cx - 2, cy - 3, cx + 1, cy); context.Line(cx + 1, cy, cx - 2, cy + 3); }
				draw(TCV("Details"), clip.left + 20, clip.right, top, m_textColor);
			}
			else if (row.kind == TooltipReport::SourceLink)
			{
				for (size_t part = firstVisiblePart(top, line, layout.label.size()); part < layout.label.size() && top < clip.bottom; ++part)
				{
					int right = Min(int(clip.right), int(clip.left) + layout.linkWidths[part]);
					draw(layout.label[part], clip.left, clip.right, top, !severityColors ? m_textColor : row.severity == LogEntryType_Info ? m_recvColor : rowColor, -1, layout.copyOffset + layout.labelOffsets[part]);
					if (m_tooltipHoveredSource == &row.source)
					{
						context.SetPen(m_recvPen); context.Line(clip.left, top + line - 2, right, top + line - 2);
					}
					RECT hit{clip.left, Max(int(clip.top), top), right, Min(int(clip.bottom), top + line)};
					if (hit.right > hit.left && hit.bottom > hit.top) m_tooltipSourceLinks.push_back({hit, &row.source});
					top += line;
				}
			}
			else if (row.kind == TooltipReport::Title || row.kind == TooltipReport::Text || row.kind == TooltipReport::Note)
			{
				int lineHeight = row.kind == TooltipReport::Title ? headingLine : line;
				for (size_t part = firstVisiblePart(top, lineHeight, layout.label.size()); part < layout.label.size() && top < clip.bottom; ++part) { draw(layout.label[part], clip.left, clip.right, top, rowColor, -1, layout.copyOffset + layout.labelOffsets[part]); top += lineHeight; }
			}
			else if (row.kind == TooltipReport::Section)
			{
				if (!layout.errorHeading)
				{
					context.SetPen(m_separatorPen); context.Line(clip.left, top + 2, clip.right, top + 2);
					top += sectionGap;
				}
				for (size_t part = firstVisiblePart(top, headingLine, layout.label.size()); part < layout.label.size() && top < clip.bottom; ++part) { draw(layout.label[part], clip.left, clip.right, top, m_textColor, -1, layout.copyOffset + layout.labelOffsets[part]); top += headingLine; }
			}
			else if (row.kind == TooltipReport::Pair)
			{
				int valueLeft = clip.left + layout.valueOffset;
				if (row.marker != ~0u)
				{
					context.SetTextColor(row.marker); context.Text(clip.left, top, TCV("\u25CF"), nullptr);
				}
				int ly = top, vy = top;
				for (size_t part = firstVisiblePart(ly, line, layout.label.size()); part < layout.label.size() && ly < clip.bottom; ++part) { draw(layout.label[part], clip.left + int(row.indent) * gap + (row.marker != ~0u ? 12 : 0), valueLeft - labelGap, ly, m_mutedColor, -1, layout.copyOffset + layout.labelOffsets[part]); ly += line; }
				if (int(i) == report.durationRow) draw(row.value, valueLeft, clip.right, top, m_textColor, -1, layout.copyValueOffsets[0]);
				else for (size_t part = firstVisiblePart(vy, line, layout.value.size()); part < layout.value.size() && vy < clip.bottom; ++part) { draw(layout.value[part], valueLeft, clip.right, vy, m_textColor, -1, layout.copyValueOffsets[0] + layout.valueOffsets[part]); vy += line; }
			}
			else
			{
				int right = clip.left + report.statWidths[0], ly = top;
				for (size_t part = firstVisiblePart(ly, line, layout.label.size()); part < layout.label.size() && ly < clip.bottom; ++part) { draw(layout.label[part], clip.left + int(row.indent) * gap, right, ly, row.mutedLabel ? m_mutedColor : m_textColor, -1, layout.copyOffset + layout.labelOffsets[part]); ly += line; }
				StringView numbers[] = {row.value, row.time, row.bytes};
				bool firstColumn = true;
				for (int c = 0; c != 3; ++c)
					if (report.statWidths[c + 1])
					{
						int left = right + (firstColumn ? labelGap : numberGap); right = left + report.statWidths[c + 1]; firstColumn = false;
						draw(numbers[c], left, Min(right, int(clip.right)), top, m_textColor, layout.numberWidths[c], layout.copyValueOffsets[c]);
					}
			}
		}
		context.PopClip();
		if (footer)
		{
			int fy = clip.bottom + 2;
			context.SetFont(m_tooltipFont); context.SetPen(m_separatorPen);
			context.Line(clip.left, fy, clip.right, fy);
			int hintLeft = clip.left;
			if (m_selectionPinned)
			{
				// Keep the state visible even when an action replaces the shortcut hint.
				// A font-relative cell avoids per-frame text measurement.
				hintLeft = Min(int(clip.right), int(clip.left) + m_tooltipFont.height * 4);
				context.SetFont(m_tooltipTitleFont);
				draw(TCV("Pinned"), clip.left, hintLeft, fy + 2, m_textColor);
				context.SetFont(m_tooltipFont);
			}
			StringView footerText = m_selectionPinned ? TCV("Drag to select \u00B7 Ctrl+C \u00B7 scroll \u00B7 Esc") : report.interactive ? TCV("Double-click to pin and open files") : TCV("Double-click to pin and scroll");
			#if PLATFORM_MAC
			if (m_selectionPinned) footerText = TCV("Drag to select \u00B7 Cmd+C \u00B7 scroll \u00B7 Esc");
			#endif
			#if PLATFORM_LINUX
			if (!m_selectionPinned) footerText = TCV("Double-click to pin details");
			#endif
			if (m_selectionPinned && clip.right - hintLeft < m_tooltipFont.height * 22)
			{
				#if !PLATFORM_MAC
				footerText = clip.right - hintLeft >= m_tooltipFont.height * 12 ? TCV("Drag \u00B7 Ctrl+C \u00B7 Esc") : TCV("Ctrl+C \u00B7 Esc");
				#else
				footerText = clip.right - hintLeft >= m_tooltipFont.height * 12 ? TCV("Drag \u00B7 Cmd+C \u00B7 Esc") : TCV("Cmd+C \u00B7 Esc");
				#endif
			}
			if (!m_tooltipActionStatus.empty()) footerText = m_tooltipActionStatus;
			if (preparing) footerText = TCV("Loading more diagnostics... \u00B7 scroll \u00B7 Esc");
			draw(footerText, hintLeft, clip.right, fy + 2, m_mutedColor);
		}
		if (m_tooltipScrollbarTrack.right > m_tooltipScrollbarTrack.left)
		{
			context.FillRect(m_tooltipScrollbarTrack, m_traceButtonBrush);
			context.FillRect(m_tooltipScrollbarThumb, m_traceButtonSelectedBrush);
		}
		context.SetFont(m_defaultFont); context.SetTextColor(m_textColor);
	}

	const SourceLocation* Visualizer::GetTooltipSourceLink(POINT point) const
	{
		if (!m_selectionPinned) return nullptr;
		for (auto& link : m_tooltipSourceLinks)
			if (point.x >= link.rect.left && point.x < link.rect.right && point.y >= link.rect.top && point.y < link.rect.bottom) return link.source;
		return nullptr;
	}

	bool Visualizer::HandleTooltipDetailsClick(POINT point)
	{
		if (!m_selectionPinned || !m_processSelected || m_tooltipInteractionReport != &m_processReport ||
			point.x < m_tooltipDetailsRect.left || point.x >= m_tooltipDetailsRect.right ||
			point.y < m_tooltipDetailsRect.top || point.y >= m_tooltipDetailsRect.bottom) return false;
		m_config.ProcessTooltipDetailsExpanded = !m_config.ProcessTooltipDetailsExpanded;
		m_selectionPinned = true;
		ClearTooltipInteraction();
		m_processReport.rows.clear();
		MarkSettingsDirty();
		Redraw(false);
		return true;
	}

	bool Visualizer::HandlePinnedTooltipClick(POINT point)
	{
		if (!m_selectionPinned) return false;
		if (auto* target = GetTooltipSourceLink(point))
		{
			SourceLocation source = *target;
			m_tooltipActionStatus = OpenSourceFile(source) ? TC("") : TC("Could not open here. Right-click the link to copy its path.");
			Redraw(false);
			return true;
		}
		return point.x >= m_tooltipBounds.left && point.x < m_tooltipBounds.right && point.y >= m_tooltipBounds.top && point.y < m_tooltipBounds.bottom;
	}
}
