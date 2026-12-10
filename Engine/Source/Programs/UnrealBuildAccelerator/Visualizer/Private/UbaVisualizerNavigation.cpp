// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"
#include <cmath>

namespace uba
{
	static constexpr double HorizontalScaleBasePixelsPerSecond = 25.0;
	static constexpr double HorizontalScaleStepsPerDoubling = 10.0;

	static double StepHorizontalScale(double pixelsPerSecond, int steps)
	{
		if (!steps) return pixelsPerSecond;
		pixelsPerSecond = Max(pixelsPerSecond, 0.000001);
		double continuousStep = std::log2(pixelsPerSecond / HorizontalScaleBasePixelsPerSecond) * HorizontalScaleStepsPerDoubling;
		// Auto-fit may start between ladder values. Always move in the requested
		// direction; values already on the ladder advance exactly one step.
		constexpr double stepEpsilon = 0.00001;
		int ladderStep = steps > 0 ? int(std::floor(continuousStep + stepEpsilon)) + steps : int(std::ceil(continuousStep - stepEpsilon)) + steps;
		return HorizontalScaleBasePixelsPerSecond * std::exp2(double(ladderStep) / HorizontalScaleStepsPerDoubling);
	}

	void Visualizer::PanView(float dx, float dy)
	{
		if (m_selectionPinned) return;
		float x = m_scrollPosX, y = m_scrollPosY;
		m_scrollPosX = Max(Min(0.0f, float(m_clientWidth - m_contentWidth)), Min(0.0f, x + dx));
		m_scrollPosY = Max(Min(0.0f, float(m_clientHeight - m_contentHeight)), Min(0.0f, y + dy));
		if (dx != 0.0f) m_autoScroll = !m_traceView.finished && m_scrollPosX <= float(m_clientWidth - m_contentWidth);
		if (x != m_scrollPosX || y != m_scrollPosY) { UpdateScrollbars(true); UpdateSelection(); Redraw(false); }
	}

	void Visualizer::EndScrollZoomGesture()
	{
		m_zoomScrollTarget = ~0u;
		m_zoomScrollRemainder = 0;
		m_horizontalScaleRemainder = 0;
	}

	bool Visualizer::HandleScroll(POINT point, float dx, float dy, bool control, bool horizontalZoom)
	{
		// Pinned cards own every wheel gesture, including modifier keys. Fractional
		// trackpad deltas must accumulate instead of being rounded away per event.
		if (m_selectionPinned)
		{
			if (control)
			{
				m_tooltipZoomRemainder += dy;
				int steps = int(m_tooltipZoomRemainder / 120.0f);
				if (!steps) return false;
				m_tooltipZoomRemainder -= float(steps) * 120.0f;
				u32 size = u32(Max(9, Min(20, int(m_config.tooltipFontSize) + steps)));
				if (size == m_config.tooltipFontSize) return false;
				m_config.tooltipFontSize = size;
				UpdateTooltipFonts();
				ShowZoomFeedback(ContextMenuZoomKind::Detail, 0);
				Redraw(false);
				return true;
			}
			m_tooltipZoomRemainder = 0;
			m_tooltipScrollRemainder -= dy / 3.0f;
			int pixels = int(m_tooltipScrollRemainder);
			m_tooltipScrollRemainder -= float(pixels);
			if (pixels) { m_tooltipScroll = Max(0, m_tooltipScroll + pixels); Redraw(false); }
			return false;
		}
		Visualizer::UpdateSelection(point);
		if (!control && !horizontalZoom && !m_config.ScaleHorizontalWithScrollWheel)
		{
			EndScrollZoomGesture();
			PanView(dx, dy); return false;
		}
		if (control)
		{
			// The thing under the pointer at the beginning owns the complete gesture.
			// Resizing content can move another section under a stationary pointer;
			// never let that silently redirect later wheel events.
			if (m_zoomScrollTarget == ~0u)
			{
				m_zoomScrollTarget = !IsActiveWorkView() && (m_statsSelected || m_activeProcessGraphSelected || m_activeSection == 4) ? 4 : m_activeSection;
				m_zoomScrollRemainder = 0;
				m_horizontalScaleRemainder = 0;
			}
			u32 target = m_zoomScrollTarget;
			if (target == ~0u) return false;
			m_zoomScrollRemainder += dy;
			int steps = int(m_zoomScrollRemainder / 120.0f);
			if (!steps) return false;
			m_zoomScrollRemainder -= float(steps) * 120.0f;

			const int oldContentHeight = m_contentHeight;
			const float oldScrollY = m_scrollPosY;
			const int oldHeader = IsActiveWorkView() ? GetPanelHeaderHeight() : GetSummaryHeight();
			const float oldEffectiveScale = m_config.horizontalScaleValue * m_zoomValue;
			const float timeAtCursor = oldEffectiveScale > 0.0f ? (float(point.x - m_progressRectLeft) - m_scrollPosX) / oldEffectiveScale : 0.0f;
			bool changed = false;
			bool processZoom = target == 1 || target == 2;
			if (target == 4)
			{
				u32 height = u32(Max(24, Min(GetGraphHeight() + steps * 8, 192)));
				changed = height != m_config.graphHeight;
				m_config.graphHeight = height;
			}
			if (target == 0 || target == 3)
			{
				u32 size = u32(Max(8, Min(30, int(m_config.fontSize) + steps)));
				changed = size != m_config.fontSize;
				if (changed) { m_config.fontSize = size; UpdateDefaultFont(); }
			}
			else if (target == 1)
			{
				u32 height = u32(Max(5, Min(32, int(m_config.maxActiveProcessHeight) + steps)));
				changed = height != m_config.maxActiveProcessHeight;
				m_config.maxActiveProcessHeight = height;
			}
			else if (target == 2)
			{
				u32 height = u32(Max(1, Min(128, int(m_config.boxHeight) + steps)));
				changed = height != m_config.boxHeight;
				if (changed) { m_config.boxHeight = height; UpdateProcessFont(); }
			}
			else if (target != 4) return false;
			if (!changed) return false;

			// Process zoom is two-dimensional. Its horizontal component uses the same
			// fixed exponential ladder as Process horizontal scale, then compensates
			// for the lane font's zoom term so the requested scale remains exact.
			if (processZoom)
			{
				double desiredPixelsPerSecond = StepHorizontalScale(double(oldEffectiveScale) * 50.0, steps);
				m_config.horizontalScaleValue = Max(0.001f, Min(1000.0f, float(desiredPixelsPerSecond / (50.0 * double(m_zoomValue)))));
				SetAutoScaleHorizontal(false, false);
				m_autoScroll = false;
				DirtyBitmaps(true);
			}

			RecalculateLayout();
			if (processZoom)
			{
				float newEffectiveScale = m_config.horizontalScaleValue * m_zoomValue;
				m_scrollPosX = float(point.x - m_progressRectLeft) - timeAtCursor * newEffectiveScale;
			}
			if (!IsActiveWorkView() && oldContentHeight > oldHeader && m_contentHeight > oldHeader)
			{
				float fraction = (float(point.y) - oldScrollY - float(oldHeader)) / float(oldContentHeight - oldHeader);
				fraction = Max(0.0f, Min(1.0f, fraction));
				float newContentY = float(oldHeader) + fraction * float(m_contentHeight - oldHeader);
				m_scrollPosY = float(point.y) - newContentY;
			}
			m_scrollPosX = Max(Min(0.0f, float(m_clientWidth - m_contentWidth)), Min(0.0f, m_scrollPosX));
			m_scrollPosY = Max(Min(0.0f, float(m_clientHeight - m_contentHeight)), Min(0.0f, m_scrollPosY));
			ShowZoomFeedback(ContextMenuZoomKind::Canvas, target);
			UpdateScrollbars(true); UpdateSelection(point); Redraw(false); return true;
		}
		m_zoomScrollTarget = ~0u;
		m_zoomScrollRemainder = 0;
		float delta = dy != 0 ? dy : dx;
		if (delta == 0.0f) return false;
		m_horizontalScaleRemainder += delta;
		int steps = int(m_horizontalScaleRemainder / 120.0f);
		if (!steps) return false;
		m_horizontalScaleRemainder -= float(steps) * 120.0f;
		float oldScale = m_config.horizontalScaleValue;
		if (IsActiveWorkView()) oldScale = float(GetPanelTimeTransform(GetPlayTime()).pixelsPerSecond / (50.0 * m_zoomValue));
		double oldPixelsPerSecond = double(oldScale) * 50.0 * double(m_zoomValue);
		float scale = Max(0.001f, Min(1000.0f, float(StepHorizontalScale(oldPixelsPerSecond, steps) / (50.0 * double(m_zoomValue)))));
		float anchor = float(point.x - m_progressRectLeft);
		m_scrollPosX = Min(0.0f, (m_scrollPosX - anchor) * (scale / Max(oldScale, 0.001f)) + anchor);
		m_config.horizontalScaleValue = scale;
		SetAutoScaleHorizontal(false, false); m_autoScroll = false;
		ShowZoomFeedback(ContextMenuZoomKind::Horizontal, 0);
		if (scale > oldScale) DirtyBitmaps(true);
		else if (m_config.ShowReadWriteColors)
			for (auto& session : m_traceView.sessions)
				for (auto& processor : session.processors)
					for (auto& process : processor.processes)
						if (process.createFilesTime || process.writeFilesTime) process.bitmapDirty = true;
		RecalculateLayout(); PanView(0, 0); UpdateSelection(); Redraw(false);
		return true;
	}
}
