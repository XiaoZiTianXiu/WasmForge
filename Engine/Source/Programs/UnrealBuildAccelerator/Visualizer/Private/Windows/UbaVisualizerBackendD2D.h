// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaVisualizerBackend.h"
#include "Windows/UbaVisualizerBackendGDI.h"

#include <d2d1.h>
#include <dwrite.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

namespace uba
{
	class VisualizerWin;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	class VisualizerBackendD2D final : public VisualizerBackend
	{
	public:
		static constexpr int BitmapCacheHeight = 16*1024;

		static inline D2D1::ColorF ToRgbD2D(COLORREF c)
		{
			return  ((c & 0x000000FF) << 16) | (c & 0x0000FF00) | ((c & 0x00FF0000) >> 16);
		}

		struct PaintContextD2D final : public PaintContext
		{
			PaintContextD2D(VisualizerBackendD2D& o, ID2D1RenderTarget& rt, SIZE cs)
			:	owner(o)
			,	renderTarget(rt)
			,	clientSize(cs)
			{
			}

			virtual SIZE GetClientSize() override
			{
				return clientSize;
			}
			virtual void PushClip(const RECT& r) override
			{
				renderTarget.PushAxisAlignedClip(D2D1::RectF(float(r.left), float(r.top), float(r.right), float(r.bottom)), D2D1_ANTIALIAS_MODE_ALIASED);
			}
			virtual void PopClip() override { renderTarget.PopAxisAlignedClip(); }
			virtual void SetPen(PenHandle pen) override
			{
				activePen = pen;
			}
			virtual void SetBrush(BrushHandle b) override
			{
				activeBrush = b;
			}
			virtual void SetFont(const Font& font, bool underlined = false) override
			{
				activeFont = font;
				activeFontHandle = (IDWriteTextFormat*)(underlined ? font.handleUnderlined : font.handle);
			}
			virtual void SetTextColor(COLORREF color) override
			{
				activeTextColor = color;
				if (owner.m_brushTextColor != color)
				{
					owner.m_brushTextColor = color;
					owner.m_textBrush->SetColor(ToRgbD2D(color));
				}
			}
			virtual void Text(int x, int y, StringView str, const RECT* clipRect) override
			{
				if (!activeFontHandle)
					return;

				if (clipRect)
				{
					//UBA_ASSERT(clipRect->left <= x);
					//UBA_ASSERT(clipRect->top <= y);
					D2D1_RECT_F cr = D2D1::RectF(float(clipRect->left), float(clipRect->top), float(clipRect->right), float(clipRect->bottom));
					if (cr.bottom < 0)
						return;
					renderTarget.PushAxisAlignedClip(cr, D2D1_ANTIALIAS_MODE_ALIASED);
				}
				auto g = MakeGuard([&]() { if (clipRect) renderTarget.PopAxisAlignedClip(); });
				if (auto layout = owner.GetTextLayout(activeFontHandle, str, (FontHandle)activeFontHandle == activeFont.handleUnderlined))
					renderTarget.DrawTextLayout(D2D1::Point2F(ShiftX(float(x)), float(y)), layout->layout, owner.m_textBrush);
			}
			virtual void TextInBar(int x, const RECT& bar, StringView str, const RECT* clip = nullptr) override
			{
				RECT visible = ClipBar(bar, clip);
				if (visible.right <= visible.left || visible.bottom <= visible.top) return;
				auto layout = owner.GetTextLayout(activeFontHandle, str, false);
				if (!layout) return;
				owner.MeasureLabelInk(*layout);
				int y = CenteredTextY(bar, layout->inkTop, layout->inkBottom);
				// The bar edges move with the scroll offset, the caller's clip does not
				auto visibleF = D2D1::RectF(ShiftX(float(bar.left)), float(visible.top), ShiftX(float(bar.right)), float(visible.bottom));
				if (clip) { visibleF.left = Max(visibleF.left, float(clip->left)); visibleF.right = Min(visibleF.right, float(clip->right)); }
				if (visibleF.right <= visibleF.left) return;
				renderTarget.PushAxisAlignedClip(visibleF, D2D1_ANTIALIAS_MODE_ALIASED);
				renderTarget.DrawTextLayout(D2D1::Point2F(ShiftX(float(x)), float(y)), layout->layout, owner.m_textBrush);
				renderTarget.PopAxisAlignedClip();
			}
			virtual void SetSmoothText(bool smooth) override
			{
				renderTarget.SetTextRenderingParams(smooth ? owner.m_smoothTextRenderingParams : owner.m_textRenderingParams);
				renderTarget.SetTextAntialiasMode(smooth ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
			}
			virtual void TextF(float x, float y, StringView str, const RECT* clip) override
			{
				auto layout = owner.GetTextLayout(activeFontHandle, str, false, true);
				if (!layout) return;
				if (clip) PushClip(*clip);
				renderTarget.DrawTextLayout(D2D1::Point2F(ShiftX(x), y), layout->layout, owner.m_textBrush, D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
				if (clip) PopClip();
			}
			virtual void TextInBarF(float x, float left, float top, float right, float bottom, StringView str, const RECT* clip) override
			{
				auto layout = owner.GetTextLayout(activeFontHandle, str, false, true);
				if (!layout) return;
				owner.MeasureLabelInk(*layout);
				x = ShiftX(x); left = ShiftX(left); right = ShiftX(right);
				auto visible = D2D1::RectF(left, top, right, bottom);
				if (clip) { visible.left = Max(visible.left, float(clip->left)); visible.top = Max(visible.top, float(clip->top)); visible.right = Min(visible.right, float(clip->right)); visible.bottom = Min(visible.bottom, float(clip->bottom)); }
				if (visible.right <= visible.left || visible.bottom <= visible.top) return;
				float y = top + (bottom - top - float(layout->inkBottom - layout->inkTop)) * 0.5f - float(layout->inkTop);
				renderTarget.PushAxisAlignedClip(visible, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
				renderTarget.DrawTextLayout(D2D1::Point2F(x, y), layout->layout, owner.m_textBrush, D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
				renderTarget.PopAxisAlignedClip();
			}
			virtual COLORREF GetTextColor() override
			{
				return activeTextColor;
			}
			virtual Font& GetFont() override
			{
				return activeFont;
			}
			virtual void FillRect(const RECT& r, BrushHandle b) override
			{
				D2D1_RECT_F rect = D2D1::RectF(ShiftX(float(r.left)), float(r.top), ShiftX(float(r.right)), float(r.bottom));
				renderTarget.FillRectangle(rect, (ID2D1SolidColorBrush*)b);
			}
			virtual void Rectangle(int left, int top, int right, int bottom) override
			{
				D2D1_RECT_F rect = D2D1::RectF(ShiftX(float(left))+0.5f, float(top)+0.5f, ShiftX(float(right))-0.5f, float(bottom)-0.5f);
				float strokeWidth = 1.0f;
				renderTarget.DrawRectangle(rect, (ID2D1SolidColorBrush*)activePen, strokeWidth);
			}
			virtual void Line(int fromX, int fromY, int toX, int toY) override
			{
				D2D1_POINT_2F p0 = D2D1::Point2F(ShiftX(float(fromX))+0.5f, float(fromY)+0.5f);
				D2D1_POINT_2F p1 = D2D1::Point2F(ShiftX(float(toX))+0.5f, float(toY)+0.5f);
				float strokeWidth = 1.0f;
				renderTarget.DrawLine(p0, p1, (ID2D1SolidColorBrush*)activePen, strokeWidth, nullptr);
			}
			virtual void LineF(float fromX, float fromY, float toX, float toY) override
			{
				renderTarget.DrawLine(D2D1::Point2F(ShiftX(fromX) + 0.5f, fromY + 0.5f), D2D1::Point2F(ShiftX(toX) + 0.5f, toY + 0.5f), (ID2D1SolidColorBrush*)activePen);
			}
			virtual void FillRectF(float left, float top, float right, float bottom, BrushHandle brush, float opacity = 1.0f) override
			{
				auto solid = (ID2D1SolidColorBrush*)brush;
				if (opacity != 1.0f) solid->SetOpacity(opacity);
				renderTarget.FillRectangle(D2D1::RectF(ShiftX(left), top, ShiftX(right), bottom), solid);
				if (opacity != 1.0f) solid->SetOpacity(1.0f);
			}
			virtual void SetTextOpacity(float opacity) override { owner.m_textBrush->SetOpacity(opacity); }
			virtual void SetSmoothGeometry(bool smooth) override { renderTarget.SetAntialiasMode(smooth ? D2D1_ANTIALIAS_MODE_PER_PRIMITIVE : D2D1_ANTIALIAS_MODE_ALIASED); }
			virtual void SetScrollOffsetX(float offset, int clampLeft) override { scrollOffsetX = offset; scrollClampLeft = float(clampLeft); }
			// On scaled displays a DIP is more than one pixel, integer scroll positions would step content 1.5-2 pixels
			// at a time. Snapping the sub-DIP scroll to device pixels keeps edges crisp and motion one pixel at a time.
			float SnapToPixel(float x) const { float scale = owner.m_textPixelsPerDip; return floorf(x * scale + 0.5f) / scale; }
			float ShiftX(float x) const
			{
				if (scrollOffsetX == 0.0f) return x;
				float shifted = SnapToPixel(x + scrollOffsetX);
				return x >= scrollClampLeft ? Max(shifted, scrollClampLeft) : shifted;
			}
			virtual void Polyline(u32 cacheId, const Vector<POINT>& points) override
			{
				if (points.size() < 2)
					return;
				auto& cached = owner.m_graphPaths[cacheId];
				if (!cached.geometry || cached.points.size() != points.size() || memcmp(cached.points.data(), points.data(), points.size() * sizeof(POINT)) != 0)
				{
					if (cached.geometry)
						cached.geometry->Release();
					cached.geometry = nullptr;
					if (FAILED(owner.m_d2dFactory->CreatePathGeometry(&cached.geometry)))
						return;
					ID2D1GeometrySink* sink = nullptr;
					if (FAILED(cached.geometry->Open(&sink)))
					{
						cached.geometry->Release();
						cached.geometry = nullptr;
						return;
					}
					sink->BeginFigure(D2D1::Point2F(float(points[0].x), float(points[0].y)), D2D1_FIGURE_BEGIN_HOLLOW);
					for (size_t i = 1; i < points.size(); ++i)
						sink->AddLine(D2D1::Point2F(float(points[i].x), float(points[i].y)));
					sink->EndFigure(D2D1_FIGURE_END_OPEN);
					HRESULT hr = sink->Close();
					sink->Release();
					if (FAILED(hr))
					{
						cached.geometry->Release();
						cached.geometry = nullptr;
						return;
					}
					cached.points = points;
				}
				if (scrollOffsetX != 0.0f)
				{
					D2D1::Matrix3x2F transform;
					renderTarget.GetTransform(&transform);
					renderTarget.SetTransform(transform * D2D1::Matrix3x2F::Translation(SnapToPixel(scrollOffsetX), 0.0f));
					renderTarget.DrawGeometry(cached.geometry, (ID2D1SolidColorBrush*)activePen, 1.0f);
					renderTarget.SetTransform(transform);
				}
				else
					renderTarget.DrawGeometry(cached.geometry, (ID2D1SolidColorBrush*)activePen, 1.0f);
			}
			virtual void PolyPolyline(const POINT* points, const u32* lines, u32 lineCount) override
			{
				float strokeWidth = 1.0f;
				const POINT* pointsIt = points;
				for (u32 i=0; i!=lineCount; ++i)
				{
					D2D1_POINT_2F prev = {};
					bool first = true;
					for (u32 j=0; j!=lines[i]; ++j)
					{
						D2D1_POINT_2F pf = D2D1::Point2F(ShiftX(float(pointsIt->x)), float(pointsIt->y));
						if (!first)
							renderTarget.DrawLine(prev, pf, (ID2D1SolidColorBrush*)activePen, strokeWidth, nullptr);
						first = false;
						prev = pf;
						++pointsIt;
					}
				}
			}
			virtual SIZE GetTextSize(StringView str) override
			{
				auto layout = owner.GetTextLayout(activeFontHandle, str, (FontHandle)activeFontHandle == activeFont.handleUnderlined);
				if (!layout)
					return {};
				DWRITE_TEXT_METRICS metrics{};
				layout->layout->GetMetrics(&metrics);
				return {int(metrics.width), int(metrics.height)};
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
							ID2D1BitmapRenderTarget* textRT = nullptr;
							// Every label slot includes its opaque bar background. Preserve that opacity
							// so ClearType can be cached and copied, rather than downgraded to grayscale.
							auto size = D2D1::SizeF(256.0f, float(owner.m_bitmapCacheHeight));
							auto format = D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE);
							HRESULT hr = renderTarget.CreateCompatibleRenderTarget(&size, nullptr, &format, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &textRT);
							// Skip the cached text path this frame on failure rather than storing a null render target into m_lastBitmap.
							if (FAILED(hr) || !textRT)
								return;
							textRT->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
							if (owner.m_textRenderingParams)
								textRT->SetTextRenderingParams(owner.m_textRenderingParams);

							if (owner.m_lastBitmap)
								owner.m_textBitmaps.push_back(owner.m_lastBitmap);

							owner.m_lastBitmapOffset = 0;
							owner.m_lastBitmap = textRT;
						}
						process.bitmap = (HBITMAP)owner.m_lastBitmap;
						process.bitmapOffset = owner.m_lastBitmapOffset;
						owner.m_lastBitmapOffset += textHeight;
					}
					if (lastSelectedBitmap != (ID2D1BitmapRenderTarget*)process.bitmap)
						lastSelectedBitmap = (ID2D1BitmapRenderTarget*)process.bitmap;

					lastSelectedBitmap->BeginDraw();
					PaintContextD2D textCacheContext{ owner, *lastSelectedBitmap, { 256, owner.m_bitmapCacheHeight } };
					textCacheContext.SetFont(processFont);
					func(textCacheContext);
					lastSelectedBitmap->EndDraw();
				}

				if (lastSelectedBitmap != (ID2D1BitmapRenderTarget*)process.bitmap)
					lastSelectedBitmap = (ID2D1BitmapRenderTarget*)process.bitmap;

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

				// Bitmap column 0 lands on imageLeft, the part left of the clipping rect is skipped
				float imageLeft = ShiftX(float(left));
				float destLeft = Max(imageLeft, float(clippingRect.left));
				float destRight = imageLeft + float(width);
				if (destRight <= destLeft) return;
				D2D1_RECT_F destRect = D2D1::RectF(destLeft, float(rect.top), destRight, float(rect.top + height));
				D2D1_RECT_F sourceRect = D2D1::RectF(destLeft - imageLeft, float(bitmapOffsetY), destRight - imageLeft, float(bitmapOffsetY + height));

				ID2D1Bitmap* textBitmap = nullptr;
				lastSelectedBitmap->GetBitmap(&textBitmap);
				if (!textBitmap)
					return;
				renderTarget.DrawBitmap(textBitmap, &destRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &sourceRect);
				textBitmap->Release();
			}
			virtual POINT GetCursorClientPos() override
			{
				POINT p;
				GetCursorPos(&p);
				ScreenToClient(owner.m_owner.m_hwnd, &p);
				return owner.m_owner.ToDip(p);
			}

			VisualizerBackendD2D& owner;
			ID2D1RenderTarget& renderTarget;
			SIZE clientSize;
			PenHandle activePen = 0;
			BrushHandle activeBrush = 0;
			Font activeFont;
			IDWriteTextFormat* activeFontHandle = nullptr;
			COLORREF activeTextColor = 0;
			float scrollOffsetX = 0.0f;
			float scrollClampLeft = 0.0f;
			ID2D1BitmapRenderTarget* lastSelectedBitmap = 0;
		};

		VisualizerBackendD2D(VisualizerWin& o) : m_owner(o)
		{
		}

		struct CachedTextLayout
		{
			IDWriteTextLayout* layout = nullptr;
			int inkTop = 0, inkBottom = 0;
			bool inkMeasured = false;
		};

		// The geometric overhang can be a pixel off after hinting. Measure the
		// grid-fitted runs once when a label is first needed, using our rendering mode.
		struct InkBoundsRenderer final : IDWriteTextRenderer
		{
			IDWriteFactory* factory;
			float pixelsPerDip;
			int top = INT_MAX, bottom = INT_MIN;
			InkBoundsRenderer(IDWriteFactory* f, float scale) : factory(f), pixelsPerDip(scale) {}
			HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override
			{
				if (!result) return E_POINTER;
				*result = nullptr;
				if (id != __uuidof(IUnknown) && id != __uuidof(IDWritePixelSnapping) && id != __uuidof(IDWriteTextRenderer)) return E_NOINTERFACE;
				*result = static_cast<IDWriteTextRenderer*>(this);
				return S_OK;
			}
			ULONG STDMETHODCALLTYPE AddRef() override { return 1; } // Stack-scoped synchronous Draw callback.
			ULONG STDMETHODCALLTYPE Release() override { return 1; }
			HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) override { *disabled = FALSE; return S_OK; }
			HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* transform) override { *transform = {1, 0, 0, 1, 0, 0}; return S_OK; }
			HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* scale) override { *scale = pixelsPerDip; return S_OK; }
			HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE mode, const DWRITE_GLYPH_RUN* run, const DWRITE_GLYPH_RUN_DESCRIPTION*, IUnknown*) override
			{
				IDWriteGlyphRunAnalysis* analysis = nullptr;
				HRESULT hr = factory->CreateGlyphRunAnalysis(run, pixelsPerDip, nullptr, DWRITE_RENDERING_MODE_GDI_CLASSIC, mode, x, y, &analysis);
				if (FAILED(hr)) return hr;
				RECT bounds{};
				hr = analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds);
				analysis->Release();
				if (SUCCEEDED(hr) && bounds.bottom > bounds.top)
				{
					top = Min(top, int(bounds.top));
					bottom = Max(bottom, int(bounds.bottom));
				}
				return hr;
			}
			HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) override { return S_OK; }
			HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) override { return S_OK; }
			HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override { return S_OK; }
		};

		void MeasureLabelInk(CachedTextLayout& text)
		{
			if (text.inkMeasured) return;
			InkBoundsRenderer bounds(m_dwFactory, m_textPixelsPerDip);
			if (SUCCEEDED(text.layout->Draw(nullptr, &bounds, 0, 0)) && bounds.bottom > bounds.top)
			{
				text.inkTop = int(floorf(float(bounds.top) / m_textPixelsPerDip));
				text.inkBottom = int(ceilf(float(bounds.bottom) / m_textPixelsPerDip));
			}
			text.inkMeasured = true;
		}

		CachedTextLayout* GetTextLayout(IDWriteTextFormat* font, StringView str, bool underlined, bool natural = false)
		{
			if (!font)
				return nullptr;
			// Bounded per-font cache; a changing counter cannot grow it for the lifetime of a build.
			auto& layouts = (natural ? m_smoothTextLayouts : m_textLayouts)[font];
			TString key(str.data, str.count);
			auto found = layouts.find(key);
			if (found != layouts.end())
				return &found->second;
			if (layouts.size() >= 1024)
			{
				for (auto& item : layouts)
					item.second.layout->Release();
				layouts.clear();
			}
			IDWriteTextLayout* layout = nullptr;
			HRESULT created = natural ? m_dwFactory->CreateTextLayout(str.data, str.count, font, 10000.0f, 1000.0f, &layout) :
				m_dwFactory->CreateGdiCompatibleTextLayout(str.data, str.count, font, 10000.0f, 1000.0f, m_textPixelsPerDip, nullptr, FALSE, &layout);
			if (FAILED(created))
				return nullptr;
			if (underlined)
				layout->SetUnderline(TRUE, {0, str.count});
			// Measured only on layout creation, never on a cached bitmap blit.
			DWRITE_OVERHANG_METRICS ink{};
			layout->GetOverhangMetrics(&ink);
			int inkTop = int(floorf(-ink.top));
			int inkBottom = int(ceilf(layout->GetMaxHeight() + ink.bottom));
			auto entry = layouts.emplace(std::move(key), CachedTextLayout{layout, inkTop, inkBottom, natural});
			return &entry.first->second;
		}

		virtual const tchar* GetName() override { return TC("D2D"); }

		bool Create()
		{
			D2D1_FACTORY_OPTIONS options{};
			// options.debugLevel = D2D1_DEBUG_LEVEL_INFORMATION;
			if (D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, options, &m_d2dFactory) != S_OK)
				return false;
			if (DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&m_dwFactory)) != S_OK)
				return false;
			IDWriteRenderingParams* systemParams = nullptr;
			if (SUCCEEDED(m_dwFactory->CreateRenderingParams(&systemParams)))
			{
				m_dwFactory->CreateCustomRenderingParams(systemParams->GetGamma(), systemParams->GetEnhancedContrast(),
					systemParams->GetClearTypeLevel(), systemParams->GetPixelGeometry(), DWRITE_RENDERING_MODE_GDI_CLASSIC, &m_textRenderingParams);
				m_dwFactory->CreateCustomRenderingParams(systemParams->GetGamma(), systemParams->GetEnhancedContrast(),
					systemParams->GetClearTypeLevel(), systemParams->GetPixelGeometry(), DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, &m_smoothTextRenderingParams);
				systemParams->Release();
			}
			return true;
		}

		virtual void Init(void* windowHandle) override
		{
		}

		virtual void Reset() override
		{
			m_dirty = true;
			for (auto& item : m_graphPaths)
				if (item.second.geometry)
					item.second.geometry->Release();
			m_graphPaths.clear();
			if (m_textBrush)
				m_textBrush->Release();
			m_textBrush = nullptr;
			// The current atlas is not in m_textBitmaps until another atlas is allocated.
			if (m_lastBitmap)
				m_lastBitmap->Release();
			for (auto b : m_brushes)
				b->Release();
			m_brushes.clear();
			for (auto bm : m_textBitmaps)
				bm->Release();
			m_textBitmaps.clear();
			m_lastBitmap = 0;
			m_lastBitmapOffset = m_bitmapCacheHeight;
		}

		virtual void Resize(int width, int height) override
		{
			if (!m_d2dRenderTarget)
				return;
			// A failed resize leaves the target unusable; recreate it on the next
			// paint rather than presenting nothing from here on.
			if (FAILED(m_d2dRenderTarget->Resize(D2D1::SizeU(width, height))))
			{
				m_owner.DirtyBitmaps(true);
				m_d2dRenderTarget->Release();
				m_d2dRenderTarget = nullptr;
				m_owner.m_presentFailed = true;
			}
		}

		// Drawing is in DIPs; the render target's DPI maps them to the window's pixels
		void UpdateDpi()
		{
			m_dpi = m_owner.m_dpi;
			float dpi = float(m_dpi);
			m_d2dRenderTarget->SetDpi(dpi, dpi);

			// Cached layouts are GDI-compatible at a fixed pixels-per-DIP
			float pixelsPerDip = dpi / 96.0f;
			if (m_textPixelsPerDip != pixelsPerDip)
			{
				for (auto& font : m_textLayouts)
					for (auto& layout : font.second)
						layout.second.layout->Release();
				m_textLayouts.clear();
				for (auto& font : m_smoothTextLayouts)
					for (auto& item : font.second) item.second.layout->Release();
				m_smoothTextLayouts.clear();
				m_textPixelsPerDip = pixelsPerDip;
			}

			// Clamp the text cache height to the device's max bitmap size (lower on RDP / software fallbacks). It's in pixels,
			// but the cache is sized in DIPs and inherits our DPI, so convert it - else a scaled display requests >16k px.
			int maxCacheHeightDip = int(float(m_d2dRenderTarget->GetMaximumBitmapSize()) * 96.0f / dpi);
			m_bitmapCacheHeight = Min<int>(BitmapCacheHeight, maxCacheHeightDip);
			m_lastBitmapOffset = m_bitmapCacheHeight;
		}

		virtual void Paint(const Function<void(PaintContext& context, RECT rect)>& func) override
		{
			if (!m_d2dRenderTarget)
			{
				D2D1_SIZE_U size = D2D1::SizeU(m_owner.m_clientPixelWidth, m_owner.m_clientPixelHeight);
				auto prop = D2D1::RenderTargetProperties();
				auto hwndProp = D2D1::HwndRenderTargetProperties((HWND)m_owner.m_hwnd, size);
				if (m_d2dFactory->CreateHwndRenderTarget(prop, hwndProp, &m_d2dRenderTarget) != S_OK)
					return;
				m_d2dRenderTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
				if (m_textRenderingParams)
					m_d2dRenderTarget->SetTextRenderingParams(m_textRenderingParams);
				UpdateDpi();
			}
			else if (m_dpi != m_owner.m_dpi)
				UpdateDpi();

			if (m_dirty)
			{
				m_owner.InitBrushes();
				m_d2dRenderTarget->CreateSolidColorBrush(ToRgbD2D(m_owner.m_textColor), &m_textBrush);
				m_brushTextColor = m_owner.m_textColor;
				m_dirty = false;
			}
			PAINTSTRUCT ps;
			BeginPaint(m_owner.m_hwnd, &ps);

			m_d2dRenderTarget->BeginDraw();

			m_d2dRenderTarget->Clear(ToRgbD2D(m_owner.m_canvasColor));

			int clientWidth = m_owner.m_clientWidth;
			int clientHeight = m_owner.m_clientHeight;
			PaintContextD2D context(*this, *m_d2dRenderTarget, { clientWidth, clientHeight });
			func(context, { 0, 0, clientWidth, clientHeight });

			HRESULT hr = m_d2dRenderTarget->EndDraw();
			if (hr == D2DERR_RECREATE_TARGET)
			{
				m_owner.DirtyBitmaps(true);
				m_d2dRenderTarget->Release();
				m_d2dRenderTarget = nullptr;
			}
			// A failed EndDraw drops the whole frame while BeginPaint has already
			// validated the window, so the screen keeps the previous state until
			// the next unrelated invalidation. Ask the window to paint again.
			if (FAILED(hr))
				m_owner.m_presentFailed = true;

			EndPaint(m_owner.m_hwnd, &ps);
		}

		virtual PaintContext* CreateContext(int clientWidth, int clientHeight) override
		{
			return new PaintContextD2D(*this, *m_d2dRenderTarget, { m_owner.m_clientWidth, m_owner.m_clientHeight });
		}

		virtual void DeleteContext(PaintContext* context) override
		{
			delete (PaintContextD2D*)context;
		}

		virtual BrushHandle CreateSolidBrush(COLORREF color) override
		{
			ID2D1SolidColorBrush* brush;
			m_d2dRenderTarget->CreateSolidColorBrush(ToRgbD2D(color), &brush);
			m_brushes.push_back(brush);
			return (BrushHandle)brush;
		}

		virtual PenHandle CreatePen(COLORREF color) override
		{
			return (PenHandle)CreateSolidBrush(color);
		}

		virtual FontHandle CreateFont(const tchar* font, int height, bool createUnderline) override
		{
			return CreateWeightedFont(font, height, DWRITE_FONT_WEIGHT_NORMAL);
		}
		virtual FontHandle CreateWatermarkFont(int height) override
		{
			return CreateWeightedFont(TC("Segoe UI"), height, DWRITE_FONT_WEIGHT_BLACK);
		}
		FontHandle CreateProcessFont(const tchar* font, int height, bool strong) override
		{
			return CreateWeightedFont(font, height, strong ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL);
		}
		FontHandle CreateWeightedFont(const tchar* font, int height, DWRITE_FONT_WEIGHT weight)
		{
			auto style = DWRITE_FONT_STYLE_NORMAL;
			auto stretch = DWRITE_FONT_STRETCH_NORMAL;
			float lineHeight = float(Max(height, 1));
			float emSize = Max(1.0f, lineHeight * 0.75f);
			float baseline = lineHeight * 0.8f;
			IDWriteFontCollection* collection = nullptr;
			IDWriteFontFamily* family = nullptr;
			IDWriteFont* matchedFont = nullptr;
			auto releaseFonts = MakeGuard([&]() {
				if (matchedFont) matchedFont->Release();
				if (family) family->Release();
				if (collection) collection->Release();
			});
			UINT32 familyIndex = 0;
			BOOL exists = FALSE;
			if (SUCCEEDED(m_dwFactory->GetSystemFontCollection(&collection)) &&
				SUCCEEDED(collection->FindFamilyName(font, &familyIndex, &exists)) && exists &&
				SUCCEEDED(collection->GetFontFamily(familyIndex, &family)) &&
				SUCCEEDED(family->GetFirstMatchingFont(weight, stretch, style, &matchedFont)))
			{
				DWRITE_FONT_METRICS metrics{};
				matchedFont->GetMetrics(&metrics);
				float extent = float(metrics.ascent + metrics.descent);
				if (extent > 0)
				{
					emSize = lineHeight * float(metrics.designUnitsPerEm) / extent;
					baseline = lineHeight * float(metrics.ascent) / extent;
				}
			}
			IDWriteTextFormat* textFormat = 0;
			if (m_dwFactory->CreateTextFormat(font, nullptr, weight, style, stretch, emSize, L"en-us", &textFormat) != S_OK)
				return 0;
			textFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
			textFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
			textFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
			textFormat->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, lineHeight, baseline);
			return (FontHandle)textFormat;
		}

		virtual int GetFontTextWidth(const Font& font, StringView text) override
		{
			auto layout = GetTextLayout((IDWriteTextFormat*)font.handle, text, false);
			if (!layout) return 0;
			DWRITE_TEXT_METRICS metrics{};
			layout->layout->GetMetrics(&metrics);
			return int(ceilf(metrics.widthIncludingTrailingWhitespace));
		}
		virtual int GetFontInkHeight(const Font& font, StringView text) override
		{
			auto layout = GetTextLayout((IDWriteTextFormat*)font.handle, text, false);
			if (!layout) return font.height;
			MeasureLabelInk(*layout);
			return Max(1, layout->inkBottom - layout->inkTop);
		}

		virtual void DeleteFont(FontHandle font)
		{
			auto it = m_textLayouts.find((IDWriteTextFormat*)font);
			if (it != m_textLayouts.end())
			{
				for (auto& item : it->second)
					item.second.layout->Release();
				m_textLayouts.erase(it);
			}
			auto smooth = m_smoothTextLayouts.find((IDWriteTextFormat*)font);
			if (smooth != m_smoothTextLayouts.end())
			{
				for (auto& item : smooth->second) item.second.layout->Release();
				m_smoothTextLayouts.erase(smooth);
			}
			((IDWriteTextFormat*)font)->Release();
		}

		VisualizerWin& m_owner;
		ID2D1Factory* m_d2dFactory = nullptr;
		ID2D1HwndRenderTarget* m_d2dRenderTarget = nullptr;
		List<ID2D1SolidColorBrush*> m_brushes;

		IDWriteFactory* m_dwFactory = nullptr;
		IDWriteRenderingParams* m_textRenderingParams = nullptr;
		IDWriteRenderingParams* m_smoothTextRenderingParams = nullptr;
		float m_textPixelsPerDip = 1.0f;
		ID2D1SolidColorBrush* m_textBrush = nullptr;
		COLORREF m_brushTextColor = {};

		ID2D1BitmapRenderTarget* m_lastBitmap = 0;
		int m_bitmapCacheHeight = BitmapCacheHeight;
		int m_lastBitmapOffset = BitmapCacheHeight;
		Vector<ID2D1BitmapRenderTarget*> m_textBitmaps;

		u32 m_dpi = 0;
		struct GraphPath { ID2D1PathGeometry* geometry = nullptr; Vector<POINT> points; };
		UnorderedMap<u32, GraphPath> m_graphPaths;
		Map<IDWriteTextFormat*, UnorderedMap<TString, CachedTextLayout>> m_textLayouts;
		Map<IDWriteTextFormat*, UnorderedMap<TString, CachedTextLayout>> m_smoothTextLayouts;
		bool m_dirty = true;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
