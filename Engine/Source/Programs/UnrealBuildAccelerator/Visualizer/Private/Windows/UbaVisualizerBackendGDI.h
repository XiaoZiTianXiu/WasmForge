// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaVisualizerBackend.h"
#include "Windows/UbaVisualizerWin.h"

#pragma comment(lib, "Msimg32.lib")

namespace uba
{
	class VisualizerWin;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	class VisualizerBackendGDI final : public VisualizerBackend
	{
	public:
		static constexpr int BitmapCacheHeight = 1024*1024;

		struct PaintContextGDI final : public PaintContext
		{
			virtual SIZE GetClientSize() override { return clientSize; }
			virtual void PushClip(const RECT& r) override
			{
				IntersectClipRect(hdc, r.left, r.top, r.right, r.bottom);
			}
			virtual void PopClip() override { SelectClipRgn(hdc, NULL); }
			virtual void SetTextColor(COLORREF color) override { ::SetTextColor(hdc, color); }
			virtual COLORREF GetTextColor() override { return ::GetTextColor(hdc); }
			virtual void SetPen(PenHandle pen) override { ::SelectObject(hdc, pen); }
			virtual void Text(int x, int y, StringView str, const RECT* clipRect) override
			{
				::ExtTextOutW(hdc, x, y, clipRect ? ETO_CLIPPED : 0, clipRect, str.data, str.count, NULL);
			}
			virtual void TextInBar(int x, const RECT& bar, StringView str, const RECT* clip = nullptr) override
			{
				RECT visible = ClipBar(bar, clip);
				if (visible.right <= visible.left || visible.bottom <= visible.top) return;
				TEXTMETRICW metrics{};
				GetTextMetricsW(hdc, &metrics);
				MAT2 identity{};
				identity.eM11.value = identity.eM22.value = 1;
				int inkTop = INT_MAX, inkBottom = INT_MIN;
				for (u32 i = 0; i < str.count; ++i)
				{
					GLYPHMETRICS glyph{};
					if (GetGlyphOutlineW(hdc, str.data[i], GGO_METRICS, &glyph, 0, nullptr, &identity) == GDI_ERROR || !glyph.gmBlackBoxY)
						continue;
					int top = -glyph.gmptGlyphOrigin.y;
					inkTop = Min(inkTop, top);
					inkBottom = Max(inkBottom, top + int(glyph.gmBlackBoxY));
				}
				int y = CenteredTextY(bar, 0, metrics.tmHeight);
				if (inkTop != INT_MAX)
				{
					// GLYPHMETRICS are device pixels; TEXTMETRIC and the bar are logical DIPs.
					// Keep fractional bounds until the final origin to avoid rounding each edge twice.
					float scale = owner.m_owner.m_dpiScale;
					float top = float(metrics.tmAscent) + float(inkTop) / scale;
					float height = float(inkBottom - inkTop) / scale;
					y = bar.top + int(roundf((float(bar.bottom - bar.top) - height) * 0.5f - top));
				}
				Text(x, y, str, &visible);
			}

			virtual void SetFont(const Font& font, bool underlined) override
			{
				if (underlined)
				{
					if (font.handleUnderlined != activeFontHandle)
						::SelectObject(hdc, font.handleUnderlined);
					activeFontHandle = font.handleUnderlined;
				}
				else
				{
					if (font.handle != activeFontHandle)
						::SelectObject(hdc, font.handle);
					activeFontHandle = font.handle;
				}
				activeFont = font;
			}

			virtual Font& GetFont() override
			{
				return activeFont;
			}

			virtual void SetBrush(BrushHandle b) override
			{
				if (lastSelectedBrush != b)
				{
					SelectObject(hdc, b);
					lastSelectedBrush = b;
				}
			}

			virtual void FillRect(const RECT& r, BrushHandle b) override
			{
				SetBrush(b);
				PatBlt(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, PATCOPY);
			}

			void FillRectF(float left, float top, float right, float bottom, BrushHandle brush, float opacity = 1.0f) override
			{
				RECT rect{int(left), int(top), int(right), int(bottom)};
				if (opacity <= 0 || rect.right <= rect.left || rect.bottom <= rect.top) return;
				if (opacity >= 1) { FillRect(rect, brush); return; }
				// Stretch a single solid pixel; allocation is independent of the panel size.
				HDC source = CreateCompatibleDC(hdc);
				HBITMAP pixel = CreateCompatibleBitmap(hdc, 1, 1);
				if (!source || !pixel)
				{
					if (source) DeleteDC(source);
					if (pixel) DeleteObject(pixel);
					FillRect(rect, brush);
					return;
				}
				auto previous = SelectObject(source, pixel);
				RECT one{0, 0, 1, 1}; ::FillRect(source, &one, HBRUSH(brush));
				BLENDFUNCTION blend{AC_SRC_OVER, 0, BYTE(opacity * 255), 0};
				AlphaBlend(hdc, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, source, 0, 0, 1, 1, blend);
				SelectObject(source, previous); DeleteObject(pixel); DeleteDC(source);
			}

			virtual void Rectangle(int left, int top, int right, int bottom) override
			{
				SetBrush((BrushHandle)GetStockObject(NULL_BRUSH));
				::Rectangle(hdc, left, top, right, bottom);
			}

			virtual void Line(int fromX, int fromY, int toX, int toY) override
			{
				::MoveToEx(hdc, fromX, fromY, NULL);
				::LineTo(hdc, toX, toY);
			}

			virtual void Polyline(u32 cacheId, const Vector<POINT>& polyLine) override
			{
				::Polyline(hdc, polyLine.data(), int(polyLine.size()));
			}

			virtual void PolyPolyline(const POINT* points, const u32* lines, u32 lineCount) override
			{
				::PolyPolyline(hdc, points, (const DWORD*)lines, int(lineCount));
			}

			virtual SIZE GetTextSize(StringView str) override
			{
				// Most hit-test contexts only inspect geometry. Allocate a measurement DC
				// lazily when a tooltip caret actually needs proportional-font metrics.
				if (!hdc)
				{
					hdc = CreateCompatibleDC(nullptr);
					if (activeFontHandle) SelectObject(hdc, activeFontHandle);
				}
				SIZE s;
				return GetTextExtentPoint32W(hdc, str.data, str.count, &s) ? s : SIZE();
			}

			virtual void DrawCached(TraceView::BitmapCache& process, RECT rect, Font& processFont, RECT clippingRect, const Function<void(PaintContext& textCacheContext)>& func) override
			{
				const int textHeight = rect.bottom - rect.top;
				if (!process.bitmap || process.bitmapDirty)
				{
					if (!process.bitmap)
					{
						if (owner.m_lastBitmapOffset + textHeight > owner.m_bitmapCacheHeight)
						{
							if (owner.m_lastBitmap)
								owner.m_textBitmaps.push_back(owner.m_lastBitmap);

							owner.m_lastBitmapOffset = 0;
							owner.m_lastBitmap = CreateCompatibleBitmap(hdc, owner.m_bitmapCacheWidth, BitmapCacheHeight);
						}
						process.bitmap = owner.m_lastBitmap;
						process.bitmapOffset = owner.m_lastBitmapOffset;
						owner.m_lastBitmapOffset += textHeight;
					}
					if (lastSelectedBitmap != process.bitmap)
					{
						SelectObject(textDC, process.bitmap);
						lastSelectedBitmap = process.bitmap;
					}

					PaintContextGDI textCacheContext{owner, NULL, textDC, clientSize };
					textCacheContext.SetFont(processFont, false);
					func(textCacheContext);
				}

				if (lastSelectedBitmap != process.bitmap)
				{
					SelectObject(textDC, process.bitmap);
					lastSelectedBitmap = process.bitmap;
				}

				int processWidth = rect.right - rect.left;
				int width = Min(processWidth, 256);
				int bitmapOffsetY = process.bitmapOffset;
				int height = textHeight;
				if (rect.top < clippingRect.top)
				{
					int clipped = clippingRect.top - rect.top;
					bitmapOffsetY += clipped;
					height -= clipped;
					rect.top = clippingRect.top;
				}
				height = Min(height, int(clippingRect.bottom - rect.top));

				int left = rect.left;
				if (left <= -256 || height <= 0)
					return;

				int bitmapOffsetX = rect.left - left;

				if (left < clippingRect.left)
				{
					int diff = clippingRect.left - left;
					rect.left = clippingRect.left;
					width -= diff;
					bitmapOffsetX += diff;
				}
				if (width > 0) BitBlt(hdc, rect.left, rect.top, width, height, textDC, bitmapOffsetX, bitmapOffsetY, SRCCOPY);
			}

			virtual POINT GetCursorClientPos() override
			{
				POINT p;
				GetCursorPos(&p);
				ScreenToClient(hwnd, &p);
				return owner.m_owner.ToDip(p);
			}

			PaintContextGDI(VisualizerBackendGDI& o, HWND hw, HDC dc, SIZE cs, HDC tdc = 0) : owner(o), hwnd(hw), hdc(dc), clientSize(cs), textDC(tdc) {}


			VisualizerBackendGDI& owner;
			HWND hwnd;
			HDC hdc;
			SIZE clientSize;

			Font activeFont;
			FontHandle activeFontHandle = nullptr;

			HDC textDC = NULL;
			BrushHandle lastSelectedBrush = 0;
			HBITMAP lastSelectedBitmap = 0;
		};

		VisualizerBackendGDI(VisualizerWin& owner) : m_owner(owner)
		{
		}

		virtual const tchar* GetName() override { return TC("GDI"); }

		virtual void Init(void* windowHandle) override
		{
			m_owner.InitBrushes();
		}

		virtual void Reset() override
		{
			for (HBITMAP bm : m_textBitmaps)
				DeleteObject(bm);
			m_textBitmaps.clear();
			DeleteObject(m_lastBitmap);
			m_lastBitmap = 0;
			m_lastBitmapOffset = m_bitmapCacheHeight;
			m_owner.InitBrushes();
		}

		virtual void Resize(int width, int height) override
		{
		}

		// Text caches are allocated in pixels but addressed in DIPs
		void UpdateCacheSize(float scale)
		{
			m_cacheScale = scale;
			m_bitmapCacheWidth = int(256.0f * scale + 0.5f);
			m_bitmapCacheHeight = int(float(BitmapCacheHeight) / scale);
			m_lastBitmapOffset = m_bitmapCacheHeight;
		}

		virtual void Paint(const Function<void(PaintContext& context, RECT rect)>& func) override
		{
			HWND hwnd = m_owner.m_hwnd;
			int clientWidth = m_owner.m_clientWidth;
			int clientHeight = m_owner.m_clientHeight;
			int pixelWidth = m_owner.m_clientPixelWidth;
			int pixelHeight = m_owner.m_clientPixelHeight;
			float scale = m_owner.m_dpiScale;

			if (m_cacheScale != scale)
				UpdateCacheSize(scale);

			HDC hdc = GetDC(hwnd);

			HDC memDC = CreateCompatibleDC(hdc);

			if (m_cachedBitmapSize.cx != pixelWidth || m_cachedBitmapSize.cy != pixelHeight)
			{
				if (m_cachedBitmap)
					DeleteObject(m_cachedBitmap);
				m_cachedBitmap = CreateCompatibleBitmap(hdc, pixelWidth, pixelHeight);
				m_cachedBitmapSize = { pixelWidth, pixelHeight };
			}
			HGDIOBJ oldBmp = SelectObject(memDC, m_cachedBitmap);

			RECT pixelRect = { 0, 0, pixelWidth, pixelHeight };
			FillRect(memDC, &pixelRect, (HBRUSH)m_owner.m_backgroundBrush);
			SetBkColor(memDC, m_owner.m_canvasColor);
			SetBkMode(memDC, TRANSPARENT);

			// Paint in DIPs and let GDI scale to pixels. The text cache DC gets the same transform so cache blits stay 1:1
			XFORM xform = { scale, 0.0f, 0.0f, scale, 0.0f, 0.0f };
			SetGraphicsMode(memDC, GM_ADVANCED);
			SetWorldTransform(memDC, &xform);

			HDC textDC = CreateCompatibleDC(memDC);
			SetGraphicsMode(textDC, GM_ADVANCED);
			SetWorldTransform(textDC, &xform);
			SetTextColor(textDC, m_owner.m_textColor);
			SelectObject(textDC, m_owner.m_processFont.handle);
			SelectObject(textDC, GetStockObject(NULL_BRUSH));
			SetBkMode(textDC, TRANSPARENT);

			HBITMAP nullBmp = CreateCompatibleBitmap(memDC, 1, 1);
			HBITMAP oldBmp2 = (HBITMAP)SelectObject(textDC, nullBmp);

			VisualizerBackendGDI::PaintContextGDI context(*this, hwnd, memDC, { clientWidth, clientHeight }, textDC);

			RECT rect = { 0, 0, clientWidth, clientHeight };
			func(context, rect);

			SelectObject(textDC, oldBmp2);
			DeleteObject(nullBmp);
			DeleteDC(textDC);

			ModifyWorldTransform(memDC, NULL, MWT_IDENTITY);
			BitBlt(hdc, 0, 0, pixelWidth, pixelHeight, memDC, 0, 0, SRCCOPY);

			SelectObject(memDC, oldBmp);
			DeleteDC(memDC);

			ReleaseDC(hwnd, hdc);
		}

		virtual PaintContext* CreateContext(int clientWidth, int clientHeight) override
		{
			return new PaintContextGDI(*this, NULL, NULL, { clientWidth, clientHeight });
		}

		virtual void DeleteContext(PaintContext* context) override
		{
			DeleteDC(((PaintContextGDI*)context)->hdc);
			delete (PaintContextGDI*)context;
		}

		virtual BrushHandle CreateSolidBrush(COLORREF color) override
		{
			return ::CreateSolidBrush(color);
		}

		virtual PenHandle CreatePen(COLORREF color) override
		{
			return ::CreatePen(PS_SOLID, 1, color);
		}

		FontHandle CreateFont(const tchar* font, int height, bool createUnderline) override
		{
			DWORD underline = createUnderline ? 1 : 0;
			return ::CreateFontW(4 - height, 0, 0, 0, FW_NORMAL, 0, underline, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, font);
		}
		FontHandle CreateWatermarkFont(int height) override
		{
			return ::CreateFontW(-height, 0, 0, 0, FW_BLACK, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
		}
		FontHandle CreateProcessFont(const tchar* font, int height, bool strong) override
		{
			return ::CreateFontW(4 - height, 0, 0, 0, strong ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, font);
		}

		int GetFontTextWidth(const Font& font, StringView text) override
		{
			HDC dc = CreateCompatibleDC(nullptr);
			auto previous = SelectObject(dc, font.handle);
			SIZE size{};
			GetTextExtentPoint32W(dc, text.data, text.count, &size);
			SelectObject(dc, previous);
			DeleteDC(dc);
			return int(size.cx);
		}

		void DeleteFont(FontHandle font)
		{
			::DeleteObject(font);
		}

		VisualizerWin& m_owner;

		HBITMAP m_cachedBitmap = 0;
		SIZE m_cachedBitmapSize = { INT_MIN, INT_MIN };

		HBITMAP m_lastBitmap = 0;
		float m_cacheScale = 0.0f;
		int m_bitmapCacheWidth = 256;
		int m_bitmapCacheHeight = BitmapCacheHeight;
		int m_lastBitmapOffset = BitmapCacheHeight;
		Vector<HBITMAP> m_textBitmaps;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
