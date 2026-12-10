// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaTraceReader.h"

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	#if !PLATFORM_WINDOWS
	struct POINT { int x; int y; };
	struct SIZE { int cx; int cy; };
	struct RECT { int left; int top; int right; int bottom; };
	using COLORREF = u32;
	#define RGB(r,g,b) ((COLORREF)((u8(r)|(u16(u8(g))<<8))|(u32(u8(b))<<16)))
	#define GET_RED(c) u8(c & 0xff)
	#define GET_GREEN(c) u8((c >> 8) & 0xff)
	#define GET_BLUE(c) u8((c >> 16) & 0xff)
	#endif

	using BrushHandle = void*;
	using PenHandle = void*;
	using FontHandle = void*;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	class VisualizerBackend
	{
	public:
		static constexpr int CachedLabelWidth = 256;
		struct Font
		{
			FontHandle handle = 0;
			FontHandle handleUnderlined = 0;
			int height = 0;
			int offset = 0;
		};

		struct PaintContext
		{
			virtual SIZE GetClientSize() = 0;
			virtual void SetPen(PenHandle pen) = 0;
			virtual void SetBrush(BrushHandle b) = 0;
			virtual void SetFont(const Font& font, bool underlined = false) = 0;
			virtual void SetTextColor(COLORREF color) = 0;
			virtual void Text(int x, int y, StringView str, const RECT* clipRect) = 0;
			virtual void TextF(float x, float y, StringView str, const RECT* clipRect) { Text(int(x), int(y), str, clipRect); }
			virtual void SetSmoothText(bool smooth) {}
			// Center the visible glyph bounds, not the font's extra line leading.
			static int CenteredTextY(const RECT& bar, int inkTop, int inkBottom)
			{
				return bar.top + (int(bar.bottom - bar.top) - (inkBottom - inkTop)) / 2 - inkTop;
			}
			static RECT ClipBar(const RECT& bar, const RECT* clip)
			{
				return clip ? RECT{Max(bar.left, clip->left), Max(bar.top, clip->top), Min(bar.right, clip->right), Min(bar.bottom, clip->bottom)} : bar;
			}
			virtual void TextInBar(int x, const RECT& bar, StringView str, const RECT* clip = nullptr)
			{
				auto& font = GetFont();
				RECT visible = ClipBar(bar, clip);
				if (visible.right > visible.left && visible.bottom > visible.top)
					Text(x, CenteredTextY(bar, 0, font.height) + font.offset, str, &visible);
			}
			virtual COLORREF GetTextColor() = 0;
			virtual void TextInBarF(float x, float left, float top, float right, float bottom, StringView str, const RECT* clip)
			{
				TextInBar(int(x), {int(left), int(top), int(right), int(bottom)}, str, clip);
			}
			virtual Font& GetFont() = 0;
			virtual void FillRect(const RECT& r, BrushHandle b) = 0;
			virtual void FillRectF(float left, float top, float right, float bottom, BrushHandle brush, float opacity = 1.0f)
			{
				if (opacity > 0.5f) FillRect({int(left), int(top), int(right), int(bottom)}, brush);
			}
			virtual void SetTextOpacity(float opacity) {}
			virtual void SetSmoothGeometry(bool smooth) {}
			// Scrolled content is laid out at integer positions. This is the scroll fraction they dropped, backends that
			// render finer than a point shift x by it. x at or right of clampLeft is not shifted past it (lane edge clamp).
			virtual void SetScrollOffsetX(float offset, int clampLeft = -0x7fffffff) {}
			virtual void Rectangle(int left, int top, int right, int bottom) = 0;
			virtual void Line(int fromX, int fromY, int toX, int toY) = 0;
			virtual void LineF(float fromX, float fromY, float toX, float toY) { Line(int(fromX), int(fromY), int(toX), int(toY)); }
			virtual void Polyline(u32 cacheId, const Vector<POINT>& polyLine) = 0;
			virtual void PolyPolyline(const POINT* points, const u32* lines, u32 lineCount) = 0;
			virtual SIZE GetTextSize(StringView str) = 0;
			virtual void DrawCached(TraceView::BitmapCache& process, RECT rect, Font& processFont, RECT clippingRect, const Function<void(PaintContext& textCacheContext)>& func) = 0;
			void DrawBarLabel(TraceView::BitmapCache& cache, const RECT& bar, Font& font, const RECT& clip, StringView text, COLORREF color, const Function<void(PaintContext&)>& paintCache)
			{
				if (bar.right - bar.left <= CachedLabelWidth)
					DrawCached(cache, bar, font, clip, paintCache);
				else
				{
					// Zoomed-in bars are few. Reuse their cached text layouts instead of
					// imposing the narrow atlas's width limit or inflating every atlas.
					COLORREF previousColor = GetTextColor();
					SetFont(font);
					SetTextColor(color);
					TextInBar(bar.left + 3, bar, text, &clip);
					SetTextColor(previousColor);
				}
			}
			virtual void EndCached() {}
			virtual void PushClip(const RECT& rect) {}
			virtual void PopClip() {}

			virtual POINT GetCursorClientPos() = 0;
		};

		virtual const tchar* GetName() = 0;
		virtual void Init(void* windowHandle) = 0;
		virtual void Reset() = 0;

		virtual void Resize(int width, int height) = 0;
		virtual void Paint(const Function<void(PaintContext& context, RECT rect)>& func) = 0;

		virtual PaintContext* CreateContext(int clientWidth, int clientHeight) = 0;
		virtual void DeleteContext(PaintContext*) = 0;

		virtual BrushHandle CreateSolidBrush(COLORREF color) = 0;
		virtual PenHandle CreatePen(COLORREF color) = 0;

		virtual FontHandle CreateFont(const tchar* font, int height, bool createUnderline) = 0;
		virtual FontHandle CreateProcessFont(const tchar* font, int height, bool strong) { return CreateFont(font, height, false); }
		virtual FontHandle CreateWatermarkFont(int height) { return CreateFont(TC("Arial Black"), height, false); }
		virtual void DeleteFont(FontHandle font) = 0;
		virtual int GetFontTextWidth(const Font& font, StringView text) { return font.height * int(text.count); }
		virtual int GetFontInkHeight(const Font& font, StringView text) { return font.height; }
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
