// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define UBA_TOOLTIP_SELECTION_TEST_ENTRY TooltipSelectionFixtureMain
#include "TooltipSelectionRegression.cpp"
#include <cmath>

int wmain(int argc, wchar_t** argv)
{
	TestLogger logger; SelectionBackend backend; VisualizerConfig config(TC("")); Visualizer v(config, logger, backend);
	auto& context = backend.context;
	v.m_clientWidth = 1100; v.m_clientHeight = 600; context.size = {1100, 600};
	v.UpdateDefaultFont(); v.UpdateProcessFont(); v.InitBrushes();
	Check(v.m_tooltipFont.height == 13 && v.m_tooltipTitleFont.height == 14, "dense detail cards default to a compact font one step larger than before and independent of interface text");
	for (bool panel : {false, true})
	for (int width : {360, 660, 1500})
	{
		v.m_config.ActiveWorkView = panel; v.m_clientWidth = width;
		auto help = v.GetSummaryButtonRect(Visualizer::Button_Help), options = v.GetSummaryButtonRect(Visualizer::Button_Options), layers = v.GetSummaryButtonRect(Visualizer::Button_Layers);
		Check(layers.right < options.left && options.right < help.left && help.right <= width, "Help follows Options without overlapping header actions");
		Visualizer::HitTestResult hit; v.HitTest(hit, context, {help.left + 2, help.top + 2});
		Check(hit.buttonSelected == Visualizer::Button_Help, "Help is reachable even with no trace in either view");
	}
	v.m_clientWidth = 1100; v.m_config.ActiveWorkView = false;
	v.m_processSelected = true; v.m_tooltipScroll = 99;
	v.ShowHelp(); v.PaintHelpTooltip(context);
	Check(v.m_helpVisible && v.m_selectionPinned && !v.m_processSelected && !v.m_paused && v.m_tooltipScroll == 0, "Help opens as a pinned card without pausing or leaving stale process selection");
	Check(v.m_tooltipTextReport == &v.m_helpReport && !v.m_tooltipTextRuns.empty(), "Help uses selectable pinned tooltip rendering");
	v.SelectAllTooltipText(); auto helpText = v.GetTooltipCopyText();
	Check(helpText.find(TC("Ctrl + scroll on graphs")) != TString::npos && helpText.find(TC("Ctrl+C / Ctrl+A")) != TString::npos, "Windows help describes actual zoom and clipboard shortcuts");
	Check(helpText.find(TC("Version\t")) != TString::npos && helpText.find(TC("Trace formats\t")) != TString::npos && helpText.find(TC("-replay[=<speed>]")) != TString::npos && helpText.find(TC("-nocopy")) != TString::npos, "Help has build version, trace compatibility and actual command-line switches");
	v.PaintHelpTooltip(context); int measured = context.measurements; v.PaintHelpTooltip(context);
	Check(context.measurements == measured && v.GetTooltipCopyText() == helpText, "warm Help painting reuses layout and preserves selection");
	u32 height = v.m_config.graphHeight, font = v.m_config.fontSize, boxes = v.m_config.boxHeight;
	float scale = v.m_config.horizontalScaleValue;
	u32 tooltipFontSize = v.m_config.tooltipFontSize;
	Check(v.HandleScroll({200, 100}, 0, 120, true, true) && v.m_config.tooltipFontSize == tooltipFontSize + 1 && v.m_tooltipFont.height == int(tooltipFontSize + 1), "Ctrl-scroll over a pinned card changes its compact font size");
	Check(v.m_tooltipScroll == 0 && height == v.m_config.graphHeight && font == v.m_config.fontSize && boxes == v.m_config.boxHeight && scale == v.m_config.horizontalScaleValue, "pinned tooltip zoom does not leak into the canvas");
	v.HandleScroll({200, 100}, 0, -120, false, false);
	Check(v.m_tooltipScroll > 0, "unmodified wheel continues to scroll a pinned card");
	v.PaintHelpTooltip(context); Check(v.GetTooltipCopyText() == helpText, "Help selection survives scrolling");
	v.m_selectionPinned = false; v.Unselect(); Check(!v.m_helpVisible && !v.m_tooltipTextReport, "dismiss releases Help and its text interaction");
	TooltipReport mac; v.BuildHelpTooltip(mac, true); v.PaintTooltipReport(context, mac);
	Check(mac.copyText.find(TC("Cmd+C / Cmd+A")) != TString::npos && mac.copyText.find(TC("Pinch on trackpad")) != TString::npos, "Mac help includes native shortcuts and gestures");
	Check(mac.copyText.find(TC("first argument")) != TString::npos && mac.copyText.find(TC("-parent=<hwnd>")) == TString::npos, "Mac command-line help documents only supported launch arguments");
	Check(TooltipTextBoundary("a\xc3\xa9z", 4, 2) == 1 && TooltipTextBoundary("a\xf0\x9f\x98\x80z", 6, 4) == 1, "UTF-8 wrapping never splits a multibyte character");
	const char16_t unicode[] = {u'a', 0xd83d, 0xde00, u'z'};
	Check(TooltipTextBoundary(unicode, 4, 2) == 1, "UTF-16 wrapping never splits a surrogate pair");

	Check(argc >= 2, "pass ui-cache fixture"); v.m_fileName.Append(argv[1]); Check(v.NewTrace(0, false), "load navigation fixture");
	bool hasConnectedSpan = false; for (size_t i = 1; i < v.m_traceView.sessions.size(); ++i) hasConnectedSpan |= !v.m_traceView.sessions[i].connectedSpans.empty();
	Check(hasConnectedSpan, "session-added events retain helper connection intervals for collapsed header timelines");
	v.m_selectionPinned = false; v.Unselect(); v.m_config.CompactView = true; v.m_config.AutoScaleHorizontal = false;
	v.m_config.boxHeight = 15; v.UpdateProcessFont();
	// Exercise the same hit-testing and wheel handler used by Win32 and Cocoa.
	auto find = [&](u32 section, bool title = false) -> POINT {
		v.RecalculateLayout();
		for (int y = v.GetSummaryHeight(); y < v.m_clientHeight - v.GetTimelineHeight(); ++y)
		{
			Visualizer::HitTestResult hit; v.HitTest(hit, context, {200, y});
			if (hit.section == section && (!title || hit.sessionSelectedIndex != ~0u)) return {200, y};
		}
		Check(false, "fixture exposes requested navigation section"); return {};
	};
	POINT title = find(0, true); font = v.m_config.fontSize; boxes = v.m_config.boxHeight;
	for (int i = 0; i < 11; ++i) Check(!v.HandleScroll(title, 0, 10, true, false), "small trackpad deltas accumulate before a zoom step");
	Check(v.m_config.fontSize == font, "fractional zoom cannot creep title size per event");
	Check(v.HandleScroll(title, 0, 10, true, false) && v.m_config.fontSize == font + 1 && v.m_config.boxHeight == boxes, "Ctrl-scroll title resizes UI independently");
	POINT graph = find(4); height = v.m_config.graphHeight;
	v.HandleScroll(graph, 0, 120, true, false);
	Check(v.m_config.fontSize == font + 2 && v.m_config.graphHeight == height, "a Ctrl-wheel gesture remains latched to its starting section when resized content moves under the pointer");
	v.EndScrollZoomGesture(); graph = find(4);
	v.HandleScroll(graph, 0, 120, true, false);
	Check(v.m_config.graphHeight == height + 8 && v.m_config.boxHeight == boxes, "Ctrl-scroll graph changes only graph height");
	v.EndScrollZoomGesture();
	POINT process = find(2); float timeScale = v.m_zoomValue * v.m_config.horizontalScaleValue;
	float timeAtCursor = float(process.x - v.m_progressRectLeft - v.m_scrollPosX) / timeScale;
	int header = v.GetSummaryHeight();
	float verticalFraction = float(process.y - v.m_scrollPosY - header) / float(v.m_contentHeight - header);
	v.HandleScroll(process, 0, 120, true, false);
	float zoomedScale = v.m_zoomValue * v.m_config.horizontalScaleValue;
	float zoomedTimeAtCursor = float(process.x - v.m_progressRectLeft - v.m_scrollPosX) / zoomedScale;
	float zoomedFraction = float(process.y - v.m_scrollPosY - header) / float(v.m_contentHeight - header);
	Check(v.m_config.boxHeight == boxes + 1 && zoomedScale > timeScale && std::abs(zoomedTimeAtCursor - timeAtCursor) < 0.01f, "Ctrl-scroll over processes zooms both lane height and time around the pointer");
	Check(std::abs(zoomedFraction - verticalFraction) < 0.01f, "vertical process zoom preserves the cursor's place in the canvas");
	v.EndScrollZoomGesture(); process = find(2); v.SetAutoScaleHorizontal(true, true);
	float before = v.m_config.horizontalScaleValue;
	v.HandleScroll(process, 0, 120, false, true);
	Check(!v.m_config.AutoScaleHorizontal && !v.m_autoScroll && v.m_config.horizontalScaleValue > before, "manual horizontal zoom persists instead of being overwritten by auto-fit");
	Check(v.m_autoScaleHorizontalPreference, "manual horizontal zoom does not overwrite the remembered auto-fit preference");
	v.SetActiveWorkView(true); u32 maximum = v.m_config.maxActiveProcessHeight;
	before = v.m_config.horizontalScaleValue;
	v.HandleScroll({200, v.GetPanelHeaderHeight() + 20}, 0, 120, true, false);
	Check(v.m_config.maxActiveProcessHeight == maximum + 1 && v.m_config.horizontalScaleValue > before && !v.m_config.AutoScaleHorizontal, "Active Work Ctrl-scroll zooms time and its maximum row height together");
	Check(v.m_autoScaleHorizontalPreference, "process zoom only suspends auto-fit for the current view");
	v.m_contentWidth = 2000; v.m_contentHeight = 1600;
	v.PanView(-10000, -10000);
	Check(v.m_scrollPosX == v.m_clientWidth - 2000 && v.m_scrollPosY == v.m_clientHeight - 1600, "pan clamps at both content edges");
	puts("PASS: Help placement/copy/cache/dismiss, compact card fonts, platform instructions, Unicode boundaries, latched cursor-anchored 2D zoom, trackpad accumulation and panning");
	return 0;
}
