// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Exercise the production D2D direct and bitmap-cache label paths on a real raster target.
#include "Windows/UbaVisualizerWin.h"
#include "Windows/UbaVisualizerBackendD2D.h"
#include "Windows/UbaVisualizerBackendGDI.h"
#include "UbaLogger.h"
#include <cstdio>
#include <cstdlib>

using namespace uba;
struct TestLogger : Logger
{
	void BeginScope() override {}
	void EndScope() override {}
	void Log(LogEntryType, const tchar* text, u32) override { wprintf(L"%s\n", text); }
};

static void Check(bool ok, const char* message)
{
	if (ok) return;
	fprintf(stderr, "FAIL: %s\n", message);
	exit(1);
}

int wmain()
{
	TestLogger logger;
	VisualizerConfig config(TC(""));
	VisualizerWin owner(config, logger);
	Check(TCV("D2D").Equals(owner.m_backend.GetName()), "D2D initialization");
	auto& backend = static_cast<VisualizerBackendD2D&>(owner.m_backend);
	const int width = 1400, height = 150;
	HDC dc = CreateCompatibleDC(nullptr);
	BITMAPINFO info{};
	info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
	void* raw = nullptr;
	HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
	Check(bitmap && raw, "DIB allocation");
	auto oldBitmap = SelectObject(dc, bitmap);
	ID2D1DCRenderTarget* target = nullptr;
	auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
	Check(SUCCEEDED(backend.m_d2dFactory->CreateDCRenderTarget(&properties, &target)), "D2D raster target");
	RECT viewport{0, 0, width, height};
	Check(SUCCEEDED(target->BindDC(dc, &viewport)), "bind DIB");
	target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
	target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
	target->SetTextRenderingParams(backend.m_textRenderingParams);
	ID2D1SolidColorBrush* background = nullptr;
	target->CreateSolidColorBrush(D2D1::ColorF(0x305743), &background);
	target->CreateSolidColorBrush(D2D1::ColorF(0xB0BEB6), &backend.m_textBrush);
	backend.m_brushTextColor = RGB(176, 190, 182);

	int checked = 0, clippedChecked = 0, maxImbalance = 0;
	for (bool dark : {true, false})
	for (const tchar* family : {TC("Segoe UI"), TC("Consolas"), TC("Arial")})
	for (int barHeight = 11; barHeight <= 64; ++barHeight)
	{
		owner.m_config.DarkMode = dark;
		owner.m_config.fontName = family;
		VisualizerBackend::Font font;
		owner.UpdateFont(font, barHeight - 1, false, true);
		Check(static_cast<IDWriteTextFormat*>(font.handle)->GetFontWeight() == (dark ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD), "process labels use regular dark / semibold light fonts");
		// Keep raster colors fixed to isolate weight, alignment and cache behavior.
		for (const tchar* label : {TC("UHT"), TC("Memory.cpp"), TC("gjpqy"), TC("[]()"), TC("Module.Core.cpp [Compile (x64)]")})
		{
			TraceView::BitmapCache cache;
			RECT direct{4, 20, 254, 20 + barHeight};
			RECT cached{264, 20, 514, 20 + barHeight};
			target->BeginDraw();
			target->Clear(D2D1::ColorF(0x15181D));
			VisualizerBackendD2D::PaintContextD2D context(backend, *target, {width, height});
			context.SetFont(font);
			context.SetTextColor(RGB(176, 190, 182));
			context.FillRect(direct, background);
			context.TextInBar(direct.left + 3, direct, ToView(label));
			context.FillRect(cached, background);
			context.DrawCached(cache, cached, font, viewport, [&](VisualizerBackend::PaintContext& textContext)
			{
				RECT slot{0, int(cache.bitmapOffset), 256, int(cache.bitmapOffset) + barHeight};
				textContext.SetTextColor(RGB(176, 190, 182));
				textContext.FillRect(slot, background);
				textContext.TextInBar(3, slot, ToView(label));
				cache.bitmapDirty = false;
			});
			Check(SUCCEEDED(target->EndDraw()), "render labels");
			auto pixels = static_cast<const u32*>(raw);
			int first = height, last = -1;
			for (int y = direct.top; y < direct.bottom; ++y)
			for (int x = direct.left; x < direct.right; ++x)
			{
				u32 pixel = pixels[y * width + x] & 0xffffff;
				Check(pixel == (pixels[y * width + x + 260] & 0xffffff), "cached and direct pixels agree");
				if (((pixel >> 16) & 255) > 60 || ((pixel >> 8) & 255) > 99 || (pixel & 255) > 79)
				{
					first = Min(first, y);
					last = Max(last, y);
				}
			}
			Check(last >= first, "visible label");
			// Horizontally clipped strings retain the full label's placement; scrolling
			// past a descender must not make the baseline jump up and down.
			int imbalance = context.GetTextSize(ToView(label)).cx > direct.right - direct.left - 3 ? 0 : abs((first - direct.top) - (direct.bottom - 1 - last));
			maxImbalance = Max(maxImbalance, imbalance);
			if (imbalance > 1)
			{
				wprintf(L"Font %s, height %d, label %s: top %d bottom %d\n", family, barHeight, label, first - direct.top, direct.bottom - 1 - last);
				Check(false, "vertical ink padding differs by more than one physical pixel");
			}
			++checked;
			if (barHeight == 11 || barHeight == 18 || barHeight == 31 || barHeight == 64)
			{
				RECT clip{0, direct.top + 3, width, direct.bottom - 2};
				target->BeginDraw();
				target->Clear(D2D1::ColorF(0x15181D));
				context.FillRect(direct, background);
				context.FillRect(cached, background);
				context.PushClip(clip);
				context.TextInBar(direct.left + 3, direct, ToView(label));
				context.PopClip();
				context.DrawCached(cache, cached, font, clip, [&](VisualizerBackend::PaintContext&) { Check(false, "warm cached label must not be rebuilt"); });
				Check(SUCCEEDED(target->EndDraw()), "render clipped labels");
				for (int y = direct.top; y < direct.bottom; ++y)
				for (int x = direct.left; x < direct.right; ++x)
					Check((pixels[y * width + x] & 0xffffff) == (pixels[y * width + x + 260] & 0xffffff), "viewport clipping crops without moving the label");
				++clippedChecked;
			}
		}
		backend.DeleteFont(font.handle);
	}
	printf("PASS: %d raster label cases and %d clipped cache reuses; direct/cache identical; max padding imbalance %d pixel\n", checked, clippedChecked, maxImbalance);
	owner.m_config.fontName = TC("Segoe UI");
	for (bool dark : {false, true})
	{
		owner.m_config.DarkMode = dark;
		owner.UpdateDefaultFont();
		owner.UpdateProcessFont();
		for (auto font : {owner.m_processFont, owner.m_panelFont, owner.m_panelSmallFont})
			Check(static_cast<IDWriteTextFormat*>(font.handle)->GetFontWeight() == (dark ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD), "theme changes refresh all process-label font tiers");
		Check(static_cast<IDWriteTextFormat*>(owner.m_defaultFont.handle)->GetFontWeight() == DWRITE_FONT_WEIGHT_NORMAL, "other UI text retains its normal weight");
	}
	{
		VisualizerBackendGDI gdi(owner);
		VisualizerBackend::Font caretFont; caretFont.height = 19; caretFont.handle = gdi.CreateFont(TC("Segoe UI"), 19, false);
		auto* measure = gdi.CreateContext(800, 500); measure->SetFont(caretFont);
		Check(measure->GetTextSize(TCV("Unknown object file format")).cx > 100, "GDI offscreen caret context measures real proportional-font widths");
		gdi.DeleteContext(measure); gdi.DeleteFont(caretFont.handle);
		for (bool strong : {false, true})
		{
			auto font = gdi.CreateProcessFont(TC("Segoe UI"), 11, strong);
			LOGFONTW description{};
			Check(GetObjectW(font, sizeof(description), &description) == sizeof(description), "GDI process font created");
			Check(description.lfWeight == (strong ? FW_SEMIBOLD : FW_NORMAL), "GDI uses the same light-mode font weight");
			gdi.DeleteFont(font);
		}
	}
	puts("PASS: theme switching refreshes overview/compact/normal panel fonts; GDI weights match");
	int wideChecked = 0;
	for (int barHeight : {18, 32, 48})
	for (int pan : {0, 300})
	{
		VisualizerBackend::Font font;
		owner.UpdateFont(font, barHeight - 1, false);
		auto label = TCV("SharedPCH.UnrealEd.Project.FPPrecise.ValApi.ValExpApi.Cpp20.cpp [Compile (x64)]");
		RECT direct{4 - pan, 20, 654, 20 + barHeight};
		RECT candidate{704 - pan, 20, 1354, 20 + barHeight};
		RECT leftClip{4, 20, 654, 20 + barHeight};
		RECT rightClip{704, 20, 1354, 20 + barHeight};
		TraceView::BitmapCache cache;
		target->BeginDraw();
		target->Clear(D2D1::ColorF(0x15181D));
		VisualizerBackendD2D::PaintContextD2D context(backend, *target, {width, height});
		context.SetFont(font);
		context.SetTextColor(RGB(176, 190, 182));
		context.FillRect(leftClip, background);
		context.FillRect(rightClip, background);
		context.TextInBar(direct.left + 3, direct, label, &leftClip);
		context.DrawBarLabel(cache, candidate, font, rightClip, label, RGB(176, 190, 182), [&](VisualizerBackend::PaintContext&) { Check(false, "wide labels must not use the 256-pixel atlas"); });
		Check(SUCCEEDED(target->EndDraw()), "render wide labels");
		auto pixels = static_cast<const u32*>(raw);
		bool hasTail = false;
		for (int y = 20; y < 20 + barHeight; ++y)
		for (int x = 4; x < 654; ++x)
		{
			u32 pixel = pixels[y * width + x] & 0xffffff;
			Check(pixel == (pixels[y * width + x + 700] & 0xffffff), "wide and horizontally panned labels match unclipped reference");
			if (x > 260 && pixel != 0x305743) hasTail = true;
		}
		if (backend.GetFontTextWidth(font, label) + 3 - pan > 260)
			Check(hasTail, "label continues beyond the old 256-pixel cut-off");
		backend.DeleteFont(font.handle);
		++wideChecked;
	}
	printf("PASS: %d wide/panned labels continue beyond the atlas limit\n", wideChecked);
	// Panel labels bypass the opaque atlas so opacity can change without rerasterizing.
	VisualizerBackend::Font panelFont;
	owner.UpdateFont(panelFont, 13, false);
	u64 previousLight = 0;
	for (float opacity : {0.2f, 0.6f, 1.0f})
	{
		target->BeginDraw();
		target->Clear(D2D1::ColorF(0x15181D));
		VisualizerBackendD2D::PaintContextD2D context(backend, *target, {width, height});
		context.SetFont(panelFont);
		context.SetTextColor(RGB(176, 190, 182));
		context.SetTextOpacity(opacity);
		context.TextInBar(7, {4, 20, 654, 36}, TCV("Module.Core.cpp [Compile (x64)]"));
		context.SetTextOpacity(1);
		Check(SUCCEEDED(target->EndDraw()), "render fading panel label");
		u64 light = 0;
		auto pixels = static_cast<const u32*>(raw);
		for (int y = 20; y < 36; ++y)
		for (int x = 4; x < 654; ++x)
			light += (pixels[y * width + x] & 255) + ((pixels[y * width + x] >> 8) & 255) + ((pixels[y * width + x] >> 16) & 255);
		Check(light > previousLight, "native D2D label opacity increases continuously");
		previousLight = light;
	}
	backend.DeleteFont(panelFont.handle);
	puts("PASS: D2D panel label fade changes actual raster output");
	VisualizerBackend::Font watermark;
	watermark.height = 150; watermark.handle = backend.CreateWatermarkFont(watermark.height);
	Check(watermark.handle && static_cast<IDWriteTextFormat*>(watermark.handle)->GetFontWeight() == DWRITE_FONT_WEIGHT_BLACK, "watermark uses actual black weight, not a regular fallback");
	Check(backend.GetFontInkHeight(watermark, TCV("Success")) > 0, "watermark sizing measures visible glyphs");
	backend.DeleteFont(watermark.handle);
	puts("PASS: watermark uses DWrite black weight and measured ink height");
	VisualizerBackend::Font movingFont;
	owner.UpdateFont(movingFont, 15, false);
	double firstCenter = 0;
	u64 previousHash = 0;
	for (float fraction : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f})
	{
		target->BeginDraw(); target->Clear(D2D1::ColorF(0x15181D));
		VisualizerBackendD2D::PaintContextD2D context(backend, *target, {width, height});
		context.SetFont(movingFont); context.SetTextColor(RGB(176, 190, 182)); context.SetSmoothText(true);
		context.TextInBarF(40 + fraction, 0, 20, 654, 40, TCV("Module.Core.cpp"), nullptr);
		context.SetSmoothText(false);
		Check(SUCCEEDED(target->EndDraw()), "draw fractional panel text");
		double weight = 0, weightedX = 0;
		u64 rasterHash = 14695981039346656037ull;
		auto pixels = static_cast<const u32*>(raw);
		for (int y = 20; y < 40; ++y)
		for (int x = 0; x < 654; ++x)
		{
			int light = int((pixels[y*width+x] >> 8) & 255) - 24;
			rasterHash = (rasterHash ^ pixels[y*width+x]) * 1099511628211ull;
			if (light > 0) { weight += light; weightedX += double(x) * light; }
		}
		Check(weight > 0, "fractional label has visible ink");
		double center = weightedX / weight;
		// Natural glyph antialiasing changes stroke coverage as well as position;
		// brightness-weighted centroids need not advance monotonically at each phase.
		if (fraction == 0) firstCenter = center;
		else Check(rasterHash != previousHash, "every quarter-pixel position produces distinct raster output without integer snapping");
		if (fraction == 1) Check(fabs(center - firstCenter - 1.0) < 0.01, "one-pixel translation moves the label exactly one pixel");
		previousHash = rasterHash;
	}
	backend.DeleteFont(movingFont.handle);
	puts("PASS: panel labels move through fractional raster positions");

	owner.m_traceView.sessions.emplace_back();
	for (u32 uiSize : {13u, 24u})
	for (u32 barHeight : {2u, 11u, 18u, 32u, 64u})
	for (u32 laneCount : {9u, 10u, 99u, 100u, 128u, 1024u})
	{
		owner.m_config.fontSize = uiSize;
		owner.m_config.boxHeight = barHeight;
		owner.m_traceView.sessions[0].processors.resize(laneCount);
		owner.UpdateDefaultFont();
		owner.UpdateProcessFont();
		if (barHeight < 11) Check(owner.m_progressRectLeft == 18, "dense lanes retain the minimal gutter");
		else
		{
			StringBuffer<> number;
			number.AppendValue(laneCount);
			Check(backend.GetFontTextWidth(owner.m_laneFont, number) <= owner.m_progressRectLeft - 10, "all lane digits fit the measured gutter");
			Check(owner.m_laneFont.height <= int(uiSize), "lane numbers do not grow with process zoom");
		}
	}
	puts("PASS: lane gutter fits 1-4 digits at multiple bar and UI font sizes");
	const u64 countKey = (1ull << 32) | 6, headingKey = (1ull << 32) | 1;
	Check(!owner.NeedsCacheStatusHeading(), "no synthetic heading without counts");
	owner.m_traceView.statusMap[countKey].text = TC("Hits 0 Misses 0");
	Check(owner.NeedsCacheStatusHeading(), "missing Cache heading restored for scheduler counts");
	owner.m_traceView.statusMap[headingKey].text = TC("Cache");
	Check(!owner.NeedsCacheStatusHeading(), "recorded heading not duplicated");
	owner.m_traceView.statusMap[headingKey].text = TC("Custom");
	Check(!owner.NeedsCacheStatusHeading(), "custom status heading preserved");
	owner.m_traceView.statusMap[headingKey].text.clear();
	owner.m_traceView.statusMap[countKey].text = TC("Other status");
	Check(!owner.NeedsCacheStatusHeading(), "unrelated status is not mislabeled");
	puts("PASS: Cache heading fallback is limited to unlabelled scheduler counters");
	background->Release();
	target->Release();
	SelectObject(dc, oldBitmap);
	DeleteObject(bitmap);
	DeleteDC(dc);
	return 0;
}
