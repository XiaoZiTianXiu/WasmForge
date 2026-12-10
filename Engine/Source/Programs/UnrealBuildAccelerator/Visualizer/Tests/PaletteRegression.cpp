// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include <cmath>

struct PaletteBackend : HeadlessBackend
{
	int resets = 0;
	BrushHandle CreateSolidBrush(COLORREF color) override { return reinterpret_cast<BrushHandle>(uintptr_t(color) + 1); }
	PenHandle CreatePen(COLORREF color) override { return CreateSolidBrush(color); }
	void Reset() override { ++resets; }
	static COLORREF Color(void* handle) { return COLORREF(reinterpret_cast<uintptr_t>(handle) - 1); }
};

static double Luminance(COLORREF color)
{
	auto linear = [](u32 v) { double s = double(v) / 255.0; return s <= 0.04045 ? s / 12.92 : pow((s + 0.055) / 1.055, 2.4); };
	return 0.2126 * linear(color & 255) + 0.7152 * linear((color >> 8) & 255) + 0.0722 * linear((color >> 16) & 255);
}
static double Contrast(COLORREF a, COLORREF b)
{
	double x = Luminance(a), y = Luminance(b);
	return (Max(x, y) + 0.05) / (Min(x, y) + 0.05);
}

static double Hue(COLORREF color, bool requireSaturation = true)
{
	double r = color & 255, g = (color >> 8) & 255, b = (color >> 16) & 255;
	double hi = Max(r, Max(g, b)), lo = Min(r, Min(g, b)), range = hi - lo;
	Check(hi > 0 && range > 0 && (!requireSaturation || range / hi >= 0.35), "resource series are not near-neutral lookalikes");
	double hue = hi == r ? (g - b) / range : hi == g ? 2 + (b - r) / range : 4 + (r - g) / range;
	return hue < 0 ? hue * 60 + 360 : hue * 60;
}

int wmain()
{
	TestLogger logger; PaletteBackend backend; VisualizerConfig config(TC("")); Visualizer view(config, logger, backend);
	COLORREF firstCanvas = 0;
	for (bool dark : {true, false, true})
	{
		view.m_config.DarkMode = dark; view.InitBrushes();
		Check(PaletteBackend::Color(view.m_backgroundBrush) == view.m_canvasColor, "canvas and theme background use one color");
		Check(Contrast(PaletteBackend::Color(view.m_cursorPen), PaletteBackend::Color(view.m_tooltipBackgroundBrush)) >= 3.0, "pinned tooltip outline is distinguishable in both themes");
		for (auto bg : {view.m_backgroundBrush, view.m_headerBrush, view.m_tooltipBackgroundBrush, view.m_traceButtonBrush, view.m_traceButtonSelectedBrush})
		{
			Check(Contrast(view.m_textColor, PaletteBackend::Color(bg)) >= 4.5, "primary text contrast on every UI surface");
			Check(Contrast(view.m_mutedColor, PaletteBackend::Color(bg)) >= 4.5, "secondary text stays readable on every UI surface");
		}
		for (auto bg : {view.m_sessionConnectedBrush[0], view.m_sessionConnectedBrush[1]})
		{
			Check(Contrast(view.m_textColor, PaletteBackend::Color(bg)) >= 4.5, "helper identity remains readable over connected-time shading");
			Check(Contrast(view.m_mutedColor, PaletteBackend::Color(bg)) >= 4.5, "helper metrics remain readable over connected-time shading");
		}
		for (auto status : view.m_sessionStatusBrush)
			Check(Contrast(PaletteBackend::Color(status), PaletteBackend::Color(view.m_headerBrush)) >= 3.0, "helper connection-status square remains obvious against the header");
		for (auto bg : {view.m_summaryHealthyBrush, view.m_summaryNeutralBrush, view.m_summaryWarningBrush, view.m_summaryErrorBrush})
			Check(Contrast(view.m_textColor, PaletteBackend::Color(bg)) >= 4.5, "build count contrast on healthy/warning/error badges");
		Check(Contrast(view.m_mutedColor, PaletteBackend::Color(view.m_summaryNeutralBrush)) >= 4.5, "race-kill badge is readable without looking like an error");
		Check(Contrast(view.m_textWarningColor, PaletteBackend::Color(view.m_summaryWarningBrush)) >= 4.5, "inline throttle warning is readable");
		Check(Contrast(view.m_textErrorColor, PaletteBackend::Color(view.m_summaryErrorBrush)) >= 4.5, "inline killing/error message is readable");
		{
			auto color = PaletteBackend::Color(view.m_errorGroupBrush);
			Check((color & 255) > ((color >> 8) & 255) && (color & 255) > ((color >> 16) & 255), "error blocks use a red-tinted background in both themes");
			for (auto foreground : {view.m_textColor, view.m_mutedColor, view.m_recvColor})
				Check(Contrast(foreground, color) >= 4.5, "error text, metadata and file links retain readable contrast on the red background");
		}
		for (auto color : {view.m_sendColor, view.m_recvColor, view.m_cpuColor, view.m_memColor, view.m_driveColor, view.m_activeProcColor})
			Check(Contrast(color, view.m_canvasColor) >= 3.0, "graph strokes stand out against canvas");
		Check(Hue(view.m_cpuColor) >= 35 && Hue(view.m_cpuColor) <= 65, "CPU keeps the familiar yellow hue in both themes");
		Check(Hue(view.m_memColor) >= 90 && Hue(view.m_memColor) <= 145, "memory uses green in both themes");
		Check(PaletteBackend::Color(view.m_cpuPen) == view.m_cpuColor && PaletteBackend::Color(view.m_memPen) == view.m_memColor, "graph pens match legend and tooltip marker colors");
		COLORREF resourceColors[] = {view.m_sendColor, view.m_recvColor, view.m_cpuColor, view.m_memColor, view.m_driveColor};
		for (int i = 0; i != 5; ++i)
			for (int j = i + 1; j != 5; ++j)
			{
				double distance = fabs(Hue(resourceColors[i]) - Hue(resourceColors[j]));
				Check(Min(distance, 360 - distance) >= 40, "resource graphs have separated hues in both themes");
			}
		double minimum = 100;
		for (int selected = 0; selected != 2; ++selected)
		{
			auto& p = view.m_processBrushes[selected];
			for (auto bg : {p.inProgress, p.inProgressRace, p.success, p.error, p.returned, p.recv, p.send, p.cacheFetchTest, p.cacheFetchDownload, p.cacheMiss, p.warning, p.idle})
			{
				double ratio = Contrast(selected ? view.m_textColor : view.m_processTextColor, PaletteBackend::Color(bg));
				minimum = Min(minimum, ratio);
				Check(ratio >= (dark ? 4.5 : 7.5), "normal and selected labels retain theme-specific contrast on all twelve process states");
			}
			for (int shift : {0, 8, 16})
				Check(abs(int((PaletteBackend::Color(p.recv) >> shift) & 255) - int((PaletteBackend::Color(p.success) >> shift) & 255)) <= 8, "read shading remains a quiet nearby completed-bar color");
			Check(fabs(Hue(PaletteBackend::Color(p.send), false) - Hue(PaletteBackend::Color(p.success), false)) <= 10, "write tails stay in the same green hue family as execution bars");
			Check(Luminance(PaletteBackend::Color(p.recv)) < Luminance(PaletteBackend::Color(p.success)) && Luminance(PaletteBackend::Color(p.success)) < Luminance(PaletteBackend::Color(p.send)), "read shading is darker and write shading is brighter than execution in both themes");
			Check(Contrast(PaletteBackend::Color(p.send), PaletteBackend::Color(p.success)) >= 1.2, "brighter write shading has a visible luminance boundary without a conflicting hue");
		}
		if (dark)
		{
			Check(Luminance(view.m_canvasColor) > Luminance(RGB(21, 24, 29)), "dark canvas is lifted from previous near-black");
			Check(Luminance(PaletteBackend::Color(view.m_processBrushes[0].success)) > Luminance(RGB(48, 87, 67)), "completed dark bars are brighter");
			if (firstCanvas) Check(view.m_canvasColor == firstCanvas, "switching back restores the complete dark palette");
			firstCanvas = view.m_canvasColor;
		}
		else Check(Luminance(view.m_canvasColor) > 0.9 && Luminance(PaletteBackend::Color(view.m_summaryHealthyBrush)) > 0.7, "light mode has light canvas and badges, not inherited dark fills");
		printf("PASS: %s palette; minimum process-label contrast %.2f:1; distinct write shading\n", dark ? "dark" : "light", minimum);
	}
	auto& process = view.m_traceView.sessions.emplace_back().processors.emplace_back().processes.emplace_back();
	auto& work = view.m_traceView.workTracks.emplace_back().records.emplace_back();
	process.bitmap = reinterpret_cast<HBITMAP>(1); process.bitmapDirty = false;
	work.bitmap = reinterpret_cast<HBITMAP>(1); work.bitmapDirty = false;
	view.DirtyBitmaps(true);
	Check(!process.bitmap && process.bitmapDirty && !work.bitmap && work.bitmapDirty && backend.resets == 1, "theme change invalidates old-colored process and worker atlases");
	return 0;
}
