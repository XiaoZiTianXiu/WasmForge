// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include "UbaFile.h"
#include "UbaVisualizer.h"
#include "UbaVisualizerMenu.h"
#include <cstdlib>

namespace uba { class VisualizerMac; }

@interface VisualizerCanvasView : NSView <NSMenuDelegate>
{
    NSTrackingArea* _tracking;
	CADisplayLink* _displayLink;
	NSTimer* _fallbackTimer;
	CFTimeInterval _lastFrameTime;
	double _panelInterval;
	bool _tickActive;
	uba::VisualizerMac* _visualizer;
	bool _mouseInside;
}
- (void)startTimer;
- (void)stopTimer;
- (void)setPanelAnimationInterval:(double)interval;
@end

namespace uba
{
	struct MessageBoxLogWriter : public LogWriter
	{
		NSWindow* _window;

		MessageBoxLogWriter(NSWindow* window) : _window(window) {}

		virtual void BeginScope() override
		{
		}

		virtual void EndScope() override
		{
		}

		virtual void Log(LogEntryType type, const tchar* str, u32 strLen, const tchar* prefix = nullptr, u32 prefixLen = 0) override
		{
			if (type > LogEntryType_Warning)
			{
				#if UBA_DEBUG
				StringBuffer<> buf;
				buf.Append(str, strLen).Append(TCV("\r\n"));
				//OutputDebugStringW(buf.data);
				#endif
				return;
			}
			NSString* text = [[NSString alloc] initWithBytes:str length:strLen encoding:NSUTF8StringEncoding];
			if (!text)
				text = @"Boo";

			auto createAlert = [&]()
			{
				NSAlert* alert = [[NSAlert alloc] init];
				alert.messageText = @"UbaVisualizer";
				alert.informativeText = text;
				[alert addButtonWithTitle:@"OK"];
				alert.alertStyle = NSAlertStyleInformational;
				return alert;
			};

			if ([NSThread isMainThread])
			{
				[NSApp activateIgnoringOtherApps:YES];
				NSAlert* alert = createAlert();
				[alert runModal];
				[alert release];
			}
			else
			{
				dispatch_sync(dispatch_get_main_queue(), ^{
					NSAlert* alert = createAlert();
					[alert beginSheetModalForWindow:_window completionHandler:^(NSModalResponse) { [alert release]; }];
				});
			}
			[text release];

			if (type == LogEntryType_Error)
				_Exit(-1);

			/*
			HWND hwnd = NULL;
			if (m_visualizer)
			{
				hwnd = m_visualizer->GetHwnd();
				m_visualizer->Lock(true);
			}

			UINT flags = type == LogEntryType_Error ? MB_ICONERROR : MB_ICONWARNING;
			if (!hwnd)
				flags |= MB_TOPMOST;
			MessageBox(hwnd, str, TC("UbaVisualizer"), flags);
			if (type == LogEntryType_Error)
				ExitProcess(~0u);
			if (m_visualizer)
				m_visualizer->Lock(false);
			*/
		}
	};

	class VisualizerBackendMac final : public VisualizerBackend
	{
	public:
		static constexpr int BitmapCacheHeight = 16*1024;

		struct Bitmap
		{
			CGContextRef ctx;
			CGImageRef img;
			void* pixels;
		};

		struct PaintContextMac final : PaintContext
		{
			virtual void PushClip(const RECT& r) override
			{
				if (!ctx) return;
				CGContextSaveGState(ctx);
				CGContextClipToRect(ctx, CGRectMake(r.left, r.top, r.right - r.left, r.bottom - r.top));
			}
			virtual void PopClip() override { if (ctx) CGContextRestoreGState(ctx); }
			virtual SIZE GetClientSize() override
 			{
				return clientSize;
			}
			virtual void SetPen(PenHandle pen) override
			{
				CGContextSetStrokeColorWithColor(ctx, (CGColorRef)pen);
			}
			virtual void SetBrush(BrushHandle b) override
			{
				CGContextSetFillColorWithColor(ctx, (CGColorRef)b);
			}
			virtual void SetFont(const Font& font, bool underlined = false) override
			{
				activeFont = font;
			}
			virtual void SetTextColor(COLORREF color) override
			{
				activeTextColor = color;
				if (activeTextColorRef)
					CFRelease(activeTextColorRef);
				float r = float(GET_RED(color))/255.0f;
				float g = float(GET_GREEN(color))/255.0f;
				float b = float(GET_BLUE(color))/255.0f;
				CGFloat comps[4] = { r, g, b, 1.0 }; // black
				activeTextColorRef = CGColorCreate(owner.colorSpaceRef, comps);
			}
			virtual void Text(int x, int y, StringView str, const RECT* clipRect) override { TextF(float(x), float(y), str, clipRect); }
			virtual void TextF(float x, float y, StringView str, const RECT* clipRect) override { DrawText(ShiftX(x), y, str, clipRect); }
			void DrawText(float x, float y, StringView str, const RECT* clipRect)
			{
				if (!ctx || !str.count || !activeFont.handle) return;
				CFStringRef text = CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(str.data), str.count, kCFStringEncodingUTF8, false);
				if (!text) return;
				const void* keys[] = {kCTFontAttributeName, kCTForegroundColorAttributeName};
				const void* values[] = {activeFont.handle, activeTextColorRef};
				CFDictionaryRef attrs = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
				CFAttributedStringRef attributed = CFAttributedStringCreate(kCFAllocatorDefault, text, attrs);
				CTLineRef line = CTLineCreateWithAttributedString(attributed);
				CGContextSaveGState(ctx);
				// Clip in absolute canvas coordinates, not relative to the text origin.
				// Keep the original glyphs: ellipsizing would disagree with selection offsets.
				if (clipRect) CGContextClipToRect(ctx, CGRectMake(clipRect->left, clipRect->top, Max(0, int(clipRect->right - clipRect->left)), Max(0, int(clipRect->bottom - clipRect->top))));
				CGContextSetAlpha(ctx, textOpacity);
				CGContextSetTextMatrix(ctx, CGAffineTransformIdentity);
				CGFloat ascent = CTFontGetAscent((CTFontRef)activeFont.handle), descent = CTFontGetDescent((CTFontRef)activeFont.handle);
				CGFloat baseline = y + (activeFont.height - ascent - descent) * .5 + ascent;
				CGContextTranslateCTM(ctx, x, baseline);
				CGContextScaleCTM(ctx, 1.0, -1.0);
				CGContextSetTextPosition(ctx, 0, 0);
				CTLineDraw(line, ctx);
				CGContextRestoreGState(ctx);
				CFRelease(line); CFRelease(attributed); CFRelease(attrs); CFRelease(text);
			}
			virtual void TextInBar(int x, const RECT& bar, StringView str, const RECT* clip = nullptr) override
			{
				TextInBarF(float(x), float(bar.left), float(bar.top), float(bar.right), float(bar.bottom), str, clip);
			}
			virtual void TextInBarF(float x, float left, float top, float right, float bottom, StringView str, const RECT* clip) override
			{
				if (!ctx || bottom <= top || right <= left) return;
				left = ShiftX(left); right = ShiftX(right);
				CGContextSaveGState(ctx);
				CGContextClipToRect(ctx, CGRectMake(left, top, right - left, bottom - top));
				DrawText(ShiftX(x), top + (bottom - top - float(activeFont.height)) * .5f, str, clip);
				CGContextRestoreGState(ctx);
			}
			void SetTextOpacity(float opacity) override { textOpacity = Max(0.0f, Min(1.0f, opacity)); }
			void SetSmoothGeometry(bool smooth) override { if (ctx) CGContextSetShouldAntialias(ctx, smooth); }
			void SetScrollOffsetX(float offset, int clampLeft) override { scrollOffsetX = offset; scrollClampLeft = float(clampLeft); }
			// Points are two device pixels on retina, integer scroll positions would step content two pixels at a time.
			// Snapping the sub-point scroll to device pixels keeps edges crisp and motion one pixel at a time.
			float ShiftX(float x) const
			{
				if (scrollOffsetX == 0.0f) return x;
				float shifted = float(floor((x + scrollOffsetX) * pixelScale + 0.5) / pixelScale);
				return x >= scrollClampLeft ? Max(shifted, scrollClampLeft) : shifted;
			}
			CGRect ShiftRect(float left, float top, float right, float bottom) const
			{
				left = ShiftX(left); right = ShiftX(right);
				return CGRectMake(left, top, right - left, bottom - top);
			}
			CGPoint ShiftPoint(const POINT& p) const { return CGPointMake(ShiftX(float(p.x)), p.y); }
			void FillRectF(float left, float top, float right, float bottom, BrushHandle brush, float opacity = 1.0f) override
			{
				if (!ctx || right <= left || bottom <= top || opacity <= 0) return;
				CGContextSaveGState(ctx); CGContextSetAlpha(ctx, opacity);
				CGContextSetFillColorWithColor(ctx, (CGColorRef)brush);
				CGContextFillRect(ctx, ShiftRect(left, top, right, bottom));
				CGContextRestoreGState(ctx);
			}
			void LineF(float x1, float y1, float x2, float y2) override
			{
				CGContextSetLineWidth(ctx, 1.0); CGContextMoveToPoint(ctx, ShiftX(x1), y1);
				CGContextAddLineToPoint(ctx, ShiftX(x2), y2); CGContextStrokePath(ctx);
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
				CGContextSetFillColorWithColor(ctx, (CGColorRef)b);
				CGContextFillRect(ctx, ShiftRect(float(r.left), float(r.top), float(r.right), float(r.bottom)));
			}
			virtual void Rectangle(int left, int top, int right, int bottom) override
			{
				CGContextSetLineWidth(ctx, 1.0);
				CGContextStrokeRect(ctx, ShiftRect(float(left), float(top), float(right), float(bottom)));
			}
			virtual void Line(int fromX, int fromY, int toX, int toY) override
			{
				LineF(float(fromX), float(fromY), float(toX), float(toY));
			}
			virtual void Polyline(u32 cacheId, const Vector<POINT>& polyLine) override
			{
				Vector<CGPoint> points;
				points.resize(polyLine.size());
				u32 i = 0;
				for (auto& p : polyLine)
					points[i++] = ShiftPoint(p);
				CGContextBeginPath(ctx);
				CGContextAddLines(ctx, points.data(), points.size());
				CGContextStrokePath(ctx);
			}
			virtual void PolyPolyline(const POINT* points, const u32* lines, u32 lineCount) override
			{
				Vector<CGPoint> p;
				for (u32 i=0; i!=lineCount; ++i)
				{
					u32 pointCount = lines[i];
					p.resize(pointCount);
					for (u32 j=0; j!=pointCount; ++j, ++points)
						p[j] = ShiftPoint(*points);
					CGContextBeginPath(ctx);
					CGContextAddLines(ctx, p.data(), p.size());
					CGContextStrokePath(ctx);
				}
			}
			virtual SIZE GetTextSize(StringView str) override
			{
				CFStringRef text = CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(str.data), static_cast<CFIndex>(str.count), kCFStringEncodingUTF8, false);
				if (!text || !activeFont.handle) { if (text) CFRelease(text); return {}; }
				const void* keys[]   = { kCTFontAttributeName };
				const void* values[] = { activeFont.handle };
				CFDictionaryRef attrs = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
				CFAttributedStringRef attr = CFAttributedStringCreate(kCFAllocatorDefault, text, attrs);
				CTLineRef line = CTLineCreateWithAttributedString(attr);

				double ascent, descent, leading;
				double width = CTLineGetTypographicBounds(line, &ascent, &descent, &leading);
				double height = ascent + descent + leading;

				CFRelease(line);
				CFRelease(attr);
				CFRelease(attrs);
				CFRelease(text);
				return { int(ceil(width)), int(ceil(height)) };
			}
			virtual void DrawCached(TraceView::BitmapCache& process, RECT rect, Font& processFont, RECT clippingRect, const Function<void(PaintContext& textCacheContext)>& func) override
			{
				const int textHeight = rect.bottom - rect.top;
				if (!process.bitmap || process.bitmapDirty)
				{
					if (!process.bitmap)
					{
						if (owner.m_lastBitmapOffset + textHeight > BitmapCacheHeight)
						{
							if (owner.m_lastBitmap)
								owner.m_textBitmaps.push_back(owner.m_lastBitmap);

							CGFloat scale = NSScreen.mainScreen.backingScaleFactor;
							if (scale <= 0)
								scale = 1.0;

							auto& b = *new Bitmap;
							size_t w = 256;
							size_t h = BitmapCacheHeight;

							w = (size_t)lround((double)w * (double)scale);
							h = (size_t)lround((double)h * (double)scale);

							size_t bytesPerRow = w * 4;
							b.pixels = calloc(h, bytesPerRow);
							CGBitmapInfo info = kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst;
							b.ctx = CGBitmapContextCreate(b.pixels, w, h, 8, bytesPerRow, owner.colorSpaceRef, info);
							CGContextScaleCTM(b.ctx, scale, scale);
							owner.m_lastBitmapOffset = 0;
							owner.m_textBitmaps.push_back(&b);
							owner.m_lastBitmap = &b;
						}
						process.bitmap = owner.m_lastBitmap;
						process.bitmapOffset = owner.m_lastBitmapOffset;
						owner.m_lastBitmapOffset += textHeight;
					}
					if (lastSelectedBitmap != (Bitmap*)process.bitmap)
						lastSelectedBitmap = (Bitmap*)process.bitmap;

					PaintContextMac textCacheContext{ owner, lastSelectedBitmap->ctx, { 256, BitmapCacheHeight } };
					textCacheContext.SetFont(activeFont);
					func(textCacheContext);

					if (lastSelectedBitmap->img)
						CGImageRelease(lastSelectedBitmap->img);
					lastSelectedBitmap->img = nullptr;
				}

				if (lastSelectedBitmap != (Bitmap*)process.bitmap)
					lastSelectedBitmap = (Bitmap*)process.bitmap;

				int processWidth = rect.right - rect.left;
				int width = Min(processWidth, 256);
				int bitmapOffsetY = process.bitmapOffset;// - processFont.height/4; // TODO: Revisit this.. something is going wrong with the bitmap offset
				int bltOffsetY = 0;
				if (bltOffsetY < 0)
				{
					bitmapOffsetY -= bltOffsetY;
					bltOffsetY = 0;
				}
				int height = textHeight;
				if (bltOffsetY + height > textHeight)
					height = textHeight - bltOffsetY;

				int left = rect.left;
				if (left <= -256 || height <= 0)
					return;

				// Bitmap column 0 lands on imageLeft, the part left of the clipping rect is skipped
				float imageLeft = ShiftX(float(left));
				float destLeft = Max(imageLeft, float(clippingRect.left));
				float destWidth = imageLeft + float(width) - destLeft;
				if (destWidth <= 0)
					return;

				BlitInfo info
				{
					*lastSelectedBitmap,
					CGRectMake(destLeft, float(rect.top + bltOffsetY), destWidth, float(height)), // dest
					CGRectMake(destLeft - imageLeft, float(bitmapOffsetY), destWidth, float(height)), // src
				};

				if (info.b.img)
					Blit(info);
				else
					m_deferredBlits.emplace_back(info);
			}

			struct BlitInfo
			{
				Bitmap& b;
				CGRect dest;
				CGRect source;
			};

			void Blit(BlitInfo& info)
			{
				CGImageRef img = info.b.img;
				CGContextSaveGState(ctx);
				CGContextClipToRect(ctx, info.dest);
				CGContextSetInterpolationQuality(ctx, kCGInterpolationNone);

				CGFloat sx = info.dest.size.width  / info.source.size.width;
				CGFloat sy = info.dest.size.height / info.source.size.height;

				// pixel-snap translation
				CGFloat scale = NSScreen.mainScreen.backingScaleFactor;
				CGFloat tx = info.dest.origin.x - info.source.origin.x * sx;
				CGFloat ty = info.dest.origin.y - info.source.origin.y * sy;
				tx = round(tx * scale) / scale;
				ty = round(ty * scale) / scale;

				CGContextTranslateCTM(ctx, tx, ty);
				CGContextScaleCTM(ctx, sx, sy);
				CGRect full = CGRectMake(0, 0, (CGFloat)256, (CGFloat)BitmapCacheHeight); // Draw whole image; clip ensures only desired region shows
				CGContextDrawImage(ctx, full, img);
				CGContextRestoreGState(ctx);
			}

			Vector<BlitInfo> m_deferredBlits;

			virtual void EndCached() override
			{
				for (auto& blit : m_deferredBlits)
				{
					if (!blit.b.img)
						blit.b.img = CGBitmapContextCreateImage(blit.b.ctx);
					Blit(blit);
				}
				m_deferredBlits.clear();
			}

			virtual POINT GetCursorClientPos() override
			{
				return owner.m_mousePos;
			}

			PaintContextMac(VisualizerBackendMac& o, CGContextRef c, SIZE s) : owner(o), ctx(c), clientSize(s)
			{
			}
			~PaintContextMac() { if (activeTextColorRef) CFRelease(activeTextColorRef); }

			VisualizerBackendMac& owner;
			CGContextRef ctx;
			SIZE clientSize;
			Font activeFont;
			COLORREF activeTextColor;
			CGColorRef activeTextColorRef = nullptr;
			float textOpacity = 1.0f;
			float scrollOffsetX = 0.0f;
			float scrollClampLeft = 0.0f;
			CGFloat pixelScale = 2.0;
			Bitmap* lastSelectedBitmap = 0;
		};

		VisualizerBackendMac()
		{
			colorSpaceRef = CGColorSpaceCreateDeviceRGB();
		}

		virtual const tchar* GetName() override
		{
			return "";
		}
		virtual void Init(void* windowHandle) override
		{
		}
		virtual void Reset() override
		{
			for (auto c : colors)
				CFRelease(c);
			colors.clear();

			for (auto b : m_textBitmaps)
			{
				CFRelease(b->ctx);
				if (b->img) CFRelease(b->img);
				free(b->pixels);
				delete b;
			}
			m_textBitmaps.clear();
			m_lastBitmap = 0;
			m_lastBitmapOffset = BitmapCacheHeight;
		}
		virtual void Resize(int width, int height) override
		{
		}
		virtual void Paint(const Function<void(PaintContext& context, RECT rect)>& func) override
		{
		}
		virtual PaintContext* CreateContext(int clientWidth, int clientHeight) override
		{
			return new PaintContextMac(*this, 0, {clientWidth, clientHeight});
		}
		virtual void DeleteContext(PaintContext* context) override
		{
			delete (PaintContextMac*)context;
		}
		virtual BrushHandle CreateSolidBrush(COLORREF color) override
		{
				float r = float(GET_RED(color))/255.0f;
				float g = float(GET_GREEN(color))/255.0f;
				float b = float(GET_BLUE(color))/255.0f;
				CGFloat comps[4] = { r, g, b, 1.0 }; // black
				CGColorRef ref = CGColorCreate(colorSpaceRef, comps);
				colors.push_back(ref);
				return ref;
		}
		virtual PenHandle CreatePen(COLORREF color) override
		{
			return CreateSolidBrush(color);
		}
		virtual FontHandle CreateFont(const tchar* font, int height, bool createUnderline) override
		{
			if (TCV("Segoe UI").Equals(font)) font = "HelveticaNeue"; // Configs can be shared with Windows.
			const CGFloat fontSize = Max(1, height - 4);
			CFStringRef fontStr = CFStringCreateWithCString(kCFAllocatorDefault, font, kCFStringEncodingUTF8);
			auto res = (FontHandle)CTFontCreateWithName(fontStr, fontSize, nullptr);
			UBA_ASSERT(res);
			CFRelease(fontStr);
			return res;
		}
		virtual void DeleteFont(FontHandle font) override
		{
			CFRelease((CTFontRef)font);
		}
		virtual int GetFontTextWidth(const Font& font, StringView text) override
		{
			PaintContextMac context(*this, nullptr, {0, 0});
			context.SetFont(font);
			return int(context.GetTextSize(text).cx);
		}

		CGColorSpaceRef colorSpaceRef;
		List<CGColorRef> colors;

		Bitmap* m_lastBitmap = 0;
		int m_lastBitmapOffset = BitmapCacheHeight;
		Vector<Bitmap*> m_textBitmaps;

		POINT m_mousePos = {};
	};

	class VisualizerMac : public Visualizer
	{
	public:
		VisualizerMac(VisualizerConfig& config, Logger& logger, VisualizerBackend& backend, VisualizerCanvasView* view) : Visualizer(config, logger, backend)
		{
			m_view = view;
			m_clientWidth = int(view.bounds.size.width); m_clientHeight = int(view.bounds.size.height);
			m_panelAnimationsAllowed = true;
		}

		void Init()
		{
			//m_config.boxHeight = 20;

			UpdateDefaultFont();
			UpdateProcessFont();
			m_popupFont.handle = m_backend.CreateFont(TC("Menlo"), 16, false);
			m_popupFont.height = 14;

			NSArray<NSString *> *args = [[NSProcessInfo processInfo] arguments];
			if (args.count > 1)
			{
				auto filePath = [args[1] UTF8String];
				char fixedPath[512];
				GetFullPathNameW(filePath, 512, fixedPath, nullptr);

				m_fileName.Append(fixedPath);
				NewTrace(0, false);
			}
			else
			{
				m_listenDone = false;
				m_listenThread.Start([this]() { ThreadListen(); return 0; });
			}
		}
		virtual void PaintEmptyScreen(PaintContext& context) override
		{
			//[[NSColor blackColor] setFill];
			//NSRect rect = NSMakeRect(50, 50, 200, 100);
			//NSRectFill(rect);
		}
		virtual void Redraw(bool now) override
		{
			[m_view setNeedsDisplay:YES];
		}
		virtual void StopUpdate() override
		{
			[m_view stopTimer];
		}
		void SchedulePanelAnimation(bool animate) override
		{
			bool visible = m_view.window && !m_view.window.miniaturized && !NSApp.hidden;
			bool panelMotion = m_config.AnimateActiveWork && (animate || WantsPanelMotion());
			double interval = visible && (WantsZoomFeedback() || panelMotion) ? (panelMotion && m_panelRows.size() <= 256 ? 1.0 / 60.0 : 1.0 / 30.0) : 0;
			[m_view setPanelAnimationInterval:interval];
		}
		void GetFontMetrics(int& outFh, int& outOffset, int height) override
		{
			outFh = height;
			outOffset = 3 - height/4;
			if (height <= 13)
				++outFh;
			if (height <= 11)
				++outFh;
			if (height <= 9)
				++outFh;
			if (height <= 8)
				++outFh;
			if (height <= 6)
				++outFh;
		}
		virtual void FinishIncompatible() override
		{
		}
		virtual void PostNewTitle(const StringView& title)
		{
			if (NSString* nsTitle = [[NSString alloc] initWithBytes:title.data length:title.count encoding:NSUTF8StringEncoding])
				dispatch_async(dispatch_get_main_queue(), ^{ [m_view.window setTitle:nsTitle]; });
		}
		bool UpdateSelection() override
		{
			return Visualizer::UpdateSelection(((VisualizerBackendMac&)m_backend).m_mousePos);
		}
		void CopyTextToClipboard(const TString& str) override
		{
			NSString* text = [[NSString alloc] initWithBytes:str.data() length:str.size() encoding:NSUTF8StringEncoding];
			if (!text)
				return;
			NSPasteboard* pasteboard = [NSPasteboard generalPasteboard];
			[pasteboard clearContents];
			[pasteboard setString:text forType:NSPasteboardTypeString];
			[text release];
		}
		void MarkSettingsDirty() override { m_settingsDirty = true; if (m_config.AutoSaveSettings) SaveSettings(); }
		void ExecutePlatformMenuCommand(u32 command) override { MenuClicked(int(command)); SaveSettings(); }
		bool HasFocus() const override { return [m_view.window isKeyWindow]; }

		void MenuClicked(int id)
		{
			if (id >= Popup_TraceFirst && u32(id - Popup_TraceFirst) < m_traceMenuKeys.size())
			{
				TString key = m_traceMenuKeys[id - Popup_TraceFirst];
				m_pendingAutoTraceKey.clear();
				if (ActivateTraceTab(key)) { [m_view startTimer]; Redraw(false); }
				return;
			}
			if (id >= Popup_GraphCompact && id <= Popup_GraphTall)
			{
				SetGraphHeight(int(GraphHeightPresets[id - Popup_GraphCompact]));
				m_settingsDirty = true;
				return;
			}
			if (id >= Popup_LayerFirst && id <= Popup_LayerLast)
			{
				bool* flags = &m_config.showProgress;
				flags[id - Popup_LayerFirst] = !flags[id - Popup_LayerFirst];
				RecalculateLayout();
				Redraw(false);
				return;
			}
			switch (id)
			{
			case Popup_ExpandAll: SetAllSessionsCollapsed(false); break;
			case Popup_CollapseAll: SetAllSessionsCollapsed(true); break;
			case Popup_PinTrace: ToggleTracePin(m_currentTraceKey); break;
			case Popup_PinDetails:
				m_tooltipAnchor = ((VisualizerBackendMac&)m_backend).m_mousePos;
				m_selectionPinned = true; Redraw(false); return;
			case Popup_ToggleSession: ToggleSession(m_sessionSelectedIndex); break;
			case Popup_Overview:
			case Popup_MinimalPanel:
				SetActiveWorkView(id == Popup_MinimalPanel);
				break;
			case Popup_Help: ShowHelp(); return;
			case Popup_AnimatePanel:
				m_config.AnimateActiveWork = !m_config.AnimateActiveWork;
				SyncActiveWorkView(GetTime(), false); Redraw(false); break;
			case Popup_Replay:
				if (NewTrace(1, false)) { [m_view startTimer]; Redraw(false); }
				return;
			case Popup_Pause: SetPlaybackPaused(true); Redraw(false); return;
			case Popup_Play: SetPlaybackPaused(false); [m_view startTimer]; Redraw(false); return;
			case Popup_JumpToEnd:
				if (NewTrace(0, false)) { [m_view startTimer]; Redraw(false); }
				return;
			case Popup_CompactView:
				if (IsActiveWorkView()) { SetActiveWorkView(false); m_config.CompactView = true; }
				else m_config.CompactView = !m_config.CompactView;
				UpdateProcessFont();
				RecalculateLayout();
				Redraw(false);
				break;
			case Popup_AutoCollapseDisconnected:
				m_config.AutoCollapseDisconnected = !m_config.AutoCollapseDisconnected;
				RecalculateLayout();
				Redraw(false);
				break;
			case Popup_CollapseNewHelpers:
				SetCollapseNewHelpers(!m_config.CollapseNewHelpers);
				break;
			case Popup_AutoShowFirstError:
				m_config.AutoShowFirstError = !m_config.AutoShowFirstError;
				m_settingsDirty = true;
				break;
			case Popup_CopySessionInfo:
				CopyTextToClipboard(GetSelectedSessionInfo());
				break;
			case Popup_CopyProcessInfo:
				CopyTextToClipboard(GetSelectedProcessInfo());
				break;
			case Popup_CopyProcessLog:
				CopyTextToClipboard(GetSelectedProcessLog());
				break;
			case Popup_CopyProcessBreadcrumbs:
				CopyTextToClipboard(GetSelectedProcessBreadcrumbs());
				break;
			case Popup_CopyWorkInfo:
				CopyTextToClipboard(GetSelectedWorkInfo());
				break;
			case Popup_ShowProcessText:
				m_config.ShowProcessText = !m_config.ShowProcessText;
				Redraw(true);
				break;
			case Popup_ShowReadWriteColors:
				m_config.ShowReadWriteColors = !m_config.ShowReadWriteColors;
				DirtyBitmaps(false);
				Redraw(true);
				break;
			case Popup_ScaleHorizontalWithScrollWheel:
				m_config.ScaleHorizontalWithScrollWheel = !m_config.ScaleHorizontalWithScrollWheel;
				break;
			case Popup_ShowAllTraces:
				m_config.ShowAllTraces = !m_config.ShowAllTraces;
				break;
			case Popup_SortActiveRemoteSessions:
				m_config.SortActiveRemoteSessions = !m_config.SortActiveRemoteSessions;
				Redraw(true);
				break;
			case Popup_AutoScaleHorizontal:
				SetAutoScaleHorizontal(!m_config.AutoScaleHorizontal, true);
				if (m_config.AutoScaleHorizontal) { m_autoScroll = true; UpdateAutoscroll(); RecalculateLayout(); }
				UpdateScrollbars(true);
				Redraw(true);
				break;
			case Popup_LockTimelineToBottom:
				m_config.LockTimelineToBottom = !m_config.LockTimelineToBottom;
				Redraw(true);
				break;
			case Popup_DarkMode:
			{
				m_config.DarkMode = !m_config.DarkMode;
				UpdateDefaultFont();
				UpdateProcessFont();
				DirtyBitmaps(true);
				//UpdateTheme();
				Redraw(true);
				break;
			}
			case Popup_IncreaseFontSize:
			case Popup_DecreaseFontSize:
				m_config.fontSize = u32(Max(10, int(m_config.fontSize) + (id == Popup_IncreaseFontSize ? 1 : -1)));
				UpdateDefaultFont(); UpdateProcessFont(); RecalculateLayout(); ShowZoomFeedback(ContextMenuZoomKind::Canvas, 0); Redraw(false); break;
			case Popup_SaveAs:
			{
				NSSavePanel* panel = [NSSavePanel savePanel]; panel.nameFieldStringValue = @"Trace.uba";
				if ([panel runModal] == NSModalResponseOK) m_trace.SaveAs(panel.URL.fileSystemRepresentation);
				break;
			}
			case Popup_SaveSettings: SaveSettings(); break;
			case Popup_OpenSettings:
				SaveSettings();
				[[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:m_config.filename.c_str()]]];
				break;
			case Popup_Quit: [NSApp terminate:nil]; break;
			case Popup_AutoSaveSettings:
				m_config.AutoSaveSettings = !m_config.AutoSaveSettings;
				break;

			}
		}

		void Paint(CGContextRef ctx, SIZE size)
		{
			auto& backend = (VisualizerBackendMac&)m_backend;

			if (backend.colors.empty())
				InitBrushes();

			m_clientWidth = size.cx;
			m_clientHeight = size.cy;

			uba::VisualizerBackendMac::PaintContextMac context(backend, ctx, size);
			if (CGFloat scale = m_view.window.backingScaleFactor; scale > 0)
				context.pixelScale = scale;
			RECT r { 0, 0, size.cx, size.cy };

			context.FillRect(r, m_backgroundBrush);
			PaintAll(context, r);
		}

		void PostNewTrace(const TString& newTrace)
		{
			m_newTraceName.Clear().Append(newTrace);
			m_usingNamed = true;
			if (!NewTrace(0, false))
			{
				// Attach failed - forget the name so the listen loop re-detects and retries on a later
				// poll instead of assuming we're attached (which would wedge with nothing rendering).
				m_newTraceName.Clear();
				m_usingNamed = false;
				return;
			}
			[m_view startTimer];
		}

		bool Update()
		{
			return UpdateTrace();
		}

		void MouseMove(CGFloat x, CGFloat y)
		{
			((VisualizerBackendMac&)m_backend).m_mousePos =  { (int)x, (int)y };
			if (m_contextMenuOpen)
			{
				if (UpdateContextMenuHover({int(x), int(y)})) Redraw(false);
				if (m_contextMenuHover != -1) [[NSCursor pointingHandCursor] set]; else [[NSCursor arrowCursor] set];
				return;
			}
			if (m_panning)
			{
				if (!m_panMoved && (std::abs(int(x) - m_panPoint.x) >= 4 || std::abs(int(y) - m_panPoint.y) >= 4))
				{
					m_panMoved = true;
					if (Unselect()) Redraw(false);
				}
				if (m_panMoved)
				{
					PanView(float(x - m_panPoint.x), float(y - m_panPoint.y));
					m_panPoint = {int(x), int(y)};
				}
				return;
			}
			if (UpdateTooltipInteraction({int(x), int(y)}) || UpdateSelection() || m_config.showCursorLine)
				Redraw(false);
			if (m_selectionPinned && m_tooltipTextReport)
			{
				if (x >= m_tooltipScrollbarTrack.left && x < m_tooltipScrollbarTrack.right && y >= m_tooltipScrollbarTrack.top && y < m_tooltipScrollbarTrack.bottom) [[NSCursor arrowCursor] set];
				else if (GetTooltipSourceLink({int(x), int(y)})) [[NSCursor pointingHandCursor] set];
				else if (x >= m_tooltipBounds.left && x < m_tooltipBounds.right && y >= m_tooltipBounds.top && y < m_tooltipBounds.bottom) [[NSCursor IBeamCursor] set];
				else [[NSCursor arrowCursor] set];
			}
			else if (IsClickableHovered()) [[NSCursor pointingHandCursor] set];
			else [[NSCursor arrowCursor] set];
		}

		void MouseDown(CGFloat x, CGFloat y, bool extend = false, bool pinHovered = false)
		{
			((VisualizerBackendMac&)m_backend).m_mousePos =  { (int)x, (int)y };
			if (m_contextMenuOpen) { HandleContextMenuClick({int(x), int(y)}); return; }
			if (m_selectionPinned)
			{
				[m_view displayIfNeeded]; // Refresh text hit rectangles after scroll/resize.
				if (BeginTooltipSelection({int(x), int(y)}, extend)) return;
				if (HandlePinnedTooltipClick({int(x), int(y)})) return;
				m_selectionPinned = false; m_tooltipScroll = 0; UnselectAndRedraw(); return;
			}
			UpdateSelection();
			if (HandleTraceControl()) { if (!m_traceView.finished) [m_view startTimer]; return; }
			if (m_buttonSelected == Button_Help) { ShowHelp(); return; }
			if (m_buttonSelected == Button_FilterCompact) { ToggleFilterCompactView(); m_settingsDirty = true; return; }
			if (pinHovered && (m_errorsSelected || m_processSelected || m_workSelected || m_sessionInfoSelected || m_statsSelected || m_activeProcessGraphSelected))
			{
				m_tooltipAnchor = {int(x), int(y)}; m_selectionPinned = true; Redraw(false); return;
			}

			if (m_sessionCollapseSelected && m_sessionSelectedIndex != ~0u)
			{
				ToggleSession(m_sessionSelectedIndex);
				return;
			}
			if (m_buttonSelected < VisualizerFlag_Count)
			{
				bool* values = &m_config.showProgress;
				values[m_buttonSelected] = !values[m_buttonSelected];
				SaveSettings();

				PaintContext* context = m_backend.CreateContext(m_clientWidth, m_clientHeight);
				HitTestResult res;
				HitTest(res, *context, { -1, -1 });
				m_backend.DeleteContext(context);
				UpdateScrollbars(true);
				Redraw(false);
			}
			else if (!m_hyperLinkSelected.empty())
			{
				OpenSelectedHyperLink();
			}
			else if (m_timelineSelected != 0 && !m_client)
			{
				if (Seek(MsToTime(u64(Max(0.0f, m_timelineSelected) * 1000.0f))))
				{
					RecalculateLayout(); UpdateAutoscroll(); [m_view startTimer]; Redraw(false);
				}
			}
			else if (m_buttonSelected == ~0u) { m_panning = true; m_panMoved = false; m_panPoint = {int(x), int(y)}; }
		}


		bool ThreadListen()
		{
			const tchar* channelName = TC("Default");

			TraceChannel channel(m_logger);
			if (!channel.Init(channelName))
			{
				m_logger.Error(TC("Failed to init trace channel '%s'"), channelName);
				return false;
			}

			m_listenChannel.Clear().Append(channelName);

			// Register as an active listener so the build side knows a visualizer is up on this channel.
			channel.StartListening();

			StringBuffer<> title;
			PostNewTitle(GetTitlePrefix(title).Appendf("Listening for new sessions on channel '%s'", channelName));

			m_listenTimeout.Create(EventResetType_Auto);

			while (!m_listenDone)
			{
				Vector<TString> traces;
				if (!channel.ReadAll(traces))
				{
					m_logger.Error(TC("Failed to read trace channel '%s'"), channelName);
					return false;
				}

				{
					SCOPED_FUTEX(m_activeTracesLock, lock);
					m_activeTraces = std::move(traces);
				}
				// Never wait on the main queue: opening a file joins this listener
				// from that queue. Coalesce notifications while it is busy.
				if (!m_traceRefreshPending.exchange(true))
					dispatch_async(dispatch_get_main_queue(), ^{
						m_traceRefreshPending = false;
						if (!m_listenDone && RefreshTraceTabs())
						{
							RecalculateLayout(); Redraw(false);
							if (!m_traceView.finished) [m_view startTimer];
						}
					});

				Sleep(500);
			}
			return true;
		}

		bool OpenHyperLink(const TString& link) override
		{
			NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:link.c_str()]];
			return url && [[NSWorkspace sharedWorkspace] openURL:url];
		}

		bool OpenSourceFile(const SourceLocation& source) override
		{
			if (!IsSourceFilePath(source.path)) return false;
			NSString* path = [NSString stringWithUTF8String:source.path.c_str()];
			if (![[NSFileManager defaultManager] fileExistsAtPath:path]) return false;
			return [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:path]];
		}

		void SaveSettings()
		{
			SaveConfig();
			m_settingsDirty = false;
		}

		VisualizerCanvasView* m_view;
		Event m_listenTimeout;
		Atomic<bool> m_listenDone;
		Atomic<bool> m_traceRefreshPending = false;
		Thread m_listenThread;
		bool m_settingsDirty = false;
		bool m_panning = false;
		bool m_panMoved = false;
		POINT m_panPoint = {};
	};
}

uba::VisualizerMac* g_visualizerMac = nullptr;


@implementation VisualizerCanvasView


- (instancetype)initWithFrame:(NSRect)frame {
	self = [super initWithFrame:frame];
	if (self)
	{
		using namespace uba;
		char fixedPath[512];
		GetFullPathNameW("~/.epic/UbaVisualizerConfig.toml", 512, fixedPath, nullptr);
		VisualizerConfig config(fixedPath);
		config.boxHeight = 14;
		config.horizontalScaleValue = 1.0f;
		config.DarkMode = true;
		config.AutoScaleHorizontal = false;
		auto writer = new MessageBoxLogWriter(self.window);

		SetCustomAssertHandler([](const tchar* text, u32 textLen, void* userData)
		{
			((MessageBoxLogWriter*)userData)->Log(LogEntryType_Error, text, textLen);
		}, writer);

		auto logger = new LoggerWithWriter(*writer);
		auto backend = new VisualizerBackendMac;

		config.Load(*logger);

		_visualizer = new VisualizerMac(config, *logger, *backend, self);
		g_visualizerMac = _visualizer;
	}
	return self;
}

- (void)startTimer {
	if (_visualizer->m_traceView.finished) return;
	if (_tickActive) return;
	_tickActive = true;
	[self updateDisplayLink];
}

- (void)stopTimer {
	if (!_tickActive) return;
	_tickActive = false;
	[self updateDisplayLink];
}

// NSTimers are not aligned with vsync and drift against the display refresh (especially 120hz ProMotion),
// which makes scrolling content step unevenly. A display link fires once per presented frame instead.
- (void)updateDisplayLink {
	bool wanted = _tickActive || _panelInterval > 0;
	if (wanted && !_displayLink)
	{
		_displayLink = [self displayLinkWithTarget:self selector:@selector(displayLinkFired:)];
		[_displayLink addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
	}
	if (_displayLink)
	{
		float rate = _tickActive || _panelInterval <= 1.0/60.0 ? 60.0f : 30.0f; // Even divisor of 60/120hz displays
		_displayLink.preferredFrameRateRange = CAFrameRateRangeMake(rate * .5f, rate, rate);
		_displayLink.paused = !wanted;
	}

	// Display links stop firing while the window is minimized or occluded, trace data must still be consumed.
	if (_tickActive && !_fallbackTimer)
	{
		_fallbackTimer = [NSTimer timerWithTimeInterval:0.2 target:self selector:@selector(fallbackTick:) userInfo:nil repeats:YES];
		[[NSRunLoop mainRunLoop] addTimer:_fallbackTimer forMode:NSRunLoopCommonModes];
	}
	else if (!_tickActive && _fallbackTimer)
	{
		[_fallbackTimer invalidate];
		_fallbackTimer = nil;
	}
}

- (void)displayLinkFired:(CADisplayLink*)link {
	_lastFrameTime = CACurrentMediaTime();
	bool redraw = false;
	if (_tickActive)
		redraw = _visualizer->Update();
	if (_panelInterval > 0)
		redraw = [self panelTick] || redraw;
	if (redraw)
		[self setNeedsDisplay:YES];
}

- (void)fallbackTick:(NSTimer*)timer {
	if (!_tickActive || CACurrentMediaTime() - _lastFrameTime < 0.2) return;
	if (_visualizer->Update())
		[self setNeedsDisplay:YES];
}

- (BOOL)isFlipped { return YES; } // top-left is 0,0

- (void)drawRect:(NSRect)dirtyRect {
   [super drawRect:dirtyRect];
	CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
	NSRect bounds = self.bounds;
	uba::SIZE size = { (int)bounds.size.width, (int)bounds.size.height };
	_visualizer->Paint(ctx, size);
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];

    if (_tracking)
	{
        [self removeTrackingArea:_tracking];
        _tracking = nil;
    }

    NSTrackingAreaOptions opts = NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect | NSTrackingMouseEnteredAndExited;

    _tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:opts owner:self userInfo:nil];
    [self addTrackingArea:_tracking];
}

- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)resignFirstResponder
{
	if (_visualizer->m_contextMenuOpen) _visualizer->CloseContextMenu(false);
	return [super resignFirstResponder];
}

- (void)flagsChanged:(NSEvent*)event
{
	if (!(event.modifierFlags & NSEventModifierFlagControl)) _visualizer->EndScrollZoomGesture();
	[super flagsChanged:event];
}

- (BOOL)performKeyEquivalent:(NSEvent*)event
{
	NSString* key = event.charactersIgnoringModifiers.lowercaseString;
	if (_visualizer->m_selectionPinned && (event.modifierFlags & NSEventModifierFlagCommand) &&
		([key isEqualToString:@"a"] || [key isEqualToString:@"c"]))
	{
		[self keyDown:event]; return YES;
	}
	return [super performKeyEquivalent:event];
}

- (void)setPanelAnimationInterval:(double)interval
{
	if (_panelInterval == interval) return;
	_panelInterval = interval;
	[self updateDisplayLink];
}

- (bool)panelTick
{
	auto now = uba::GetTime();
	bool feedbackVisible = _visualizer->WantsZoomFeedback();
	bool changed = _visualizer->AdvanceZoomFeedback(now);
	if (_visualizer->IsActiveWorkView()) changed = _visualizer->AdvancePanelAnimation(now) || _visualizer->WantsPanelMotion() || changed;
	_visualizer->SchedulePanelAnimation(_visualizer->m_panelAnimationActive);
	return feedbackVisible || changed;
}

- (void)keyDown:(NSEvent*)event
{
	using namespace uba;
	NSString* key = event.charactersIgnoringModifiers.lowercaseString;
	bool command = (event.modifierFlags & NSEventModifierFlagCommand) != 0;
	bool control = (event.modifierFlags & NSEventModifierFlagControl) != 0;
	if (_visualizer->m_contextMenuOpen)
	{
		if (event.keyCode == 53) _visualizer->CloseContextMenu(true);
		return;
	}
	if (event.keyCode == 122) { _visualizer->ShowHelp(); return; } // F1 (Fn+F1 on media-key keyboards).
	if (_visualizer->m_selectionPinned)
	{
		if (command && [key isEqualToString:@"a"]) _visualizer->SelectAllTooltipText();
		if (command && [key isEqualToString:@"c"])
		{
			auto text = _visualizer->GetTooltipCopyText(); if (!text.empty()) _visualizer->CopyTextToClipboard(text);
		}
		if (event.keyCode == 53)
		{
			_visualizer->m_selectionPinned = false; _visualizer->m_tooltipScroll = 0;
			_visualizer->UnselectAndRedraw();
		}
		return; // Never filter, seek or zoom the view behind pinned details.
	}
	if (control && event.keyCode == 48)
	{
		_visualizer->SetActiveWorkView(!_visualizer->IsActiveWorkView()); _visualizer->SaveSettings(); return;
	}
	if ((control || command) && [key isEqualToString:@"l"])
	{
		auto r = _visualizer->GetSummaryButtonRect(Visualizer::Button_Layers);
		_visualizer->OpenMenu(VisualizerMenuKind::View, {r.left, r.bottom});
		return;
	}
	if (command || control) { [super keyDown:event]; return; }
	if (event.keyCode == 49 && _visualizer->m_filterString.empty()) { _visualizer->SetPlaybackPaused(!_visualizer->m_paused); [self startTimer]; [self setNeedsDisplay:YES]; return; }
	if ([event.characters isEqualToString:@"+"] || [event.characters isEqualToString:@"-"])
	{
		_visualizer->SetReplaySpeed(Max(1u, _visualizer->m_replay) + ([event.characters isEqualToString:@"+"] ? 1 : -1));
		[self setNeedsDisplay:YES]; return;
	}
	if (event.keyCode == 53) { _visualizer->m_filterString.clear(); _visualizer->FilterChanged(); return; }
	if (event.keyCode == 51 && !_visualizer->m_filterString.empty())
	{
		auto& text = _visualizer->m_filterString;
		size_t last = text.size() - 1;
		while (last && (u8(text[last]) & 0xc0) == 0x80) --last;
		text.resize(last); _visualizer->FilterChanged(); return;
	}
	NSString* characters = event.characters;
	if (characters.length && ([characters characterAtIndex:0] > 32 || ([characters characterAtIndex:0] == 32 && !_visualizer->m_filterString.empty())) && [characters characterAtIndex:0] < 0xf700)
	{
		_visualizer->m_filterString += characters.UTF8String; _visualizer->FilterChanged(); return;
	}
	[super keyDown:event];
}

- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    [self.window setAcceptsMouseMovedEvents:YES];
}

- (void)mouseMoved:(NSEvent*)event {
	if (_mouseInside)
	{
		NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
		_visualizer->MouseMove(p.x, p.y);
	}
}

- (void)mouseEntered:(NSEvent*)event
{
    _mouseInside = true;
}

- (void)mouseExited:(NSEvent*)event
{
    _mouseInside = false;
	_visualizer->UnselectAndRedraw();
	if (_visualizer->m_tooltipHoveredSource) { _visualizer->m_tooltipHoveredSource = nullptr; _visualizer->Redraw(false); }
}

- (void)mouseDragged:(NSEvent*)event
{
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	_visualizer->MouseMove(p.x, p.y);
}

- (void)mouseUp:(NSEvent*)event
{
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	_visualizer->EndTooltipSelection({int(p.x), int(p.y)});
	_visualizer->m_panning = false;
	_visualizer->m_panMoved = false;
}

- (void)otherMouseDown:(NSEvent*)event
{
	if (event.buttonNumber != 2 || _visualizer->m_selectionPinned) return;
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	_visualizer->m_panning = true; _visualizer->m_panMoved = false; _visualizer->m_panPoint = {int(p.x), int(p.y)};
}
- (void)otherMouseDragged:(NSEvent*)event { if (event.buttonNumber == 2) [self mouseDragged:event]; }
- (void)otherMouseUp:(NSEvent*)event { if (event.buttonNumber == 2) { _visualizer->m_panning = false; _visualizer->m_panMoved = false; } }

- (void)mouseDown:(NSEvent*)event
{
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	[self.window makeFirstResponder:self];
	_visualizer->MouseMove(p.x, p.y);
	if (_visualizer->m_selectionPinned)
	{
		_visualizer->MouseDown(p.x, p.y, (event.modifierFlags & NSEventModifierFlagShift) != 0); return;
	}
	if (_visualizer->m_buttonSelected == uba::Visualizer::Button_Help) { _visualizer->ShowHelp(); return; }
	if (_visualizer->m_buttonSelected == uba::Visualizer::Button_Layers || _visualizer->m_buttonSelected == uba::Visualizer::Button_Options)
	{
		auto kind = _visualizer->m_buttonSelected == uba::Visualizer::Button_Layers ? uba::VisualizerMenuKind::View : uba::VisualizerMenuKind::Options;
		auto r = _visualizer->GetSummaryButtonRect(_visualizer->m_buttonSelected);
		_visualizer->OpenMenu(kind, {r.left, r.bottom});
		return;
	}
	if (_visualizer->m_buttonSelected == uba::Visualizer::Button_TraceMore)
	{
		auto r = _visualizer->m_traceMoreRect;
		_visualizer->OpenMenu(uba::VisualizerMenuKind::Traces, {r.left, r.bottom});
		return;
	}
	_visualizer->MouseDown(p.x, p.y, false, event.clickCount >= 2);
}

- (void)scrollWheel:(NSEvent *)event
{
	if (_visualizer->m_contextMenuOpen) { _visualizer->CloseContextMenu(false); return; }
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	_visualizer->MouseMove(p.x, p.y);
	bool control = (event.modifierFlags & NSEventModifierFlagControl) != 0;
	bool horizontal = (event.modifierFlags & (NSEventModifierFlagShift | NSEventModifierFlagCommand)) != 0;
	// Continuous trackpad input retains fractions; discrete mouse notches resize
	// by one step. The shared handler routes pinned-card input before modifiers.
	float multiplier = event.hasPreciseScrollingDeltas ? 3.0f : 120.0f;
	_visualizer->m_settingsDirty |= _visualizer->HandleScroll({int(p.x), int(p.y)},
		float(event.scrollingDeltaX) * multiplier, float(event.scrollingDeltaY) * multiplier, control, horizontal);
	if (event.hasPreciseScrollingDeltas && (event.phase == NSEventPhaseEnded || event.phase == NSEventPhaseCancelled)) _visualizer->EndScrollZoomGesture();
	if ((event.phase == NSEventPhaseEnded || !event.hasPreciseScrollingDeltas) && _visualizer->m_settingsDirty)
		_visualizer->SaveSettings();
}

- (void)magnifyWithEvent:(NSEvent *)event
{
	if (_visualizer->m_selectionPinned) return;
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	if (event.phase == NSEventPhaseBegan) _visualizer->EndScrollZoomGesture();
	_visualizer->m_settingsDirty |= _visualizer->HandleScroll({int(p.x), int(p.y)}, 0, float(event.magnification) * 1200.0f, true, false);
	if (event.phase == NSEventPhaseEnded || event.phase == NSEventPhaseCancelled)
	{
		_visualizer->EndScrollZoomGesture();
		if (_visualizer->m_settingsDirty) _visualizer->SaveSettings();
	}
}

- (NSMenu *)menuForEvent:(NSEvent *)event
{
	[self.window makeFirstResponder:self];
	[self displayIfNeeded];
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	if (!_visualizer->m_selectionPinned) _visualizer->MouseMove(p.x, p.y);
	_visualizer->OpenContextMenu({int(p.x), int(p.y)});
	return nil;
}

- (void)menuWillOpen:(NSMenu*)menu {
	if (menu.supermenu) return;
	_visualizer->m_menuOpen = true;
	[self setNeedsDisplay:YES]; [self displayIfNeeded];
}

- (void)menuDidClose:(NSMenu*)menu {
	if (menu.supermenu) return;
	_visualizer->m_menuOpen = false;
	[self setNeedsDisplay:YES];
}

- (void)onMenuItem:(NSMenuItem*)sender {
	_visualizer->MenuClicked(sender.tag);
	_visualizer->SaveSettings();
}

- (void)onAction2:(id)sender {

}

@end

@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@end

@implementation AppDelegate
- (void)windowWillClose:(NSNotification *)notification {
	[NSApp terminate:nil];
}

- (BOOL)application:(NSApplication *)sender openFile:(NSString *)filename
{
	using namespace uba;
	auto& visualizer = *g_visualizerMac;
	//m_newTraceName.Clear();//.Append(newTrace);

	visualizer.m_listenDone = true;
	visualizer.m_listenThread.Wait();

	visualizer.m_usingNamed = false;
	char fixedPath[512];
	GetFullPathNameW([filename UTF8String], 512, fixedPath, nullptr);
	visualizer.m_fileName.Clear().Append(fixedPath); // Init already appended a command line file, which also arrives here
	visualizer.NewTrace(0, false);
    return YES;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
	using namespace uba;
	auto& visualizer = *g_visualizerMac;
	visualizer.SaveSettings();
    return NSTerminateNow;
}
@end

int main(int argc, const char * argv[]) {
	@autoreleasepool {
		NSApplication* app = [NSApplication sharedApplication];
		[NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

		static AppDelegate* delegate = [[AppDelegate alloc] init]; // NSApplication does not retain its delegate, so it lives for the whole run
		app.delegate = delegate; 


		// --- Minimal menu bar with "Quit" (Cmd+Q) ---
		NSMenu *menubar = [[NSMenu alloc] init];
		NSMenuItem *appMenuItem = [[NSMenuItem alloc] init];
		[menubar addItem:appMenuItem];
		[NSApp setMainMenu:menubar];

		NSMenu *appMenu = [[NSMenu alloc] initWithTitle:@""];
		NSString *appName = [[NSProcessInfo processInfo] processName];
		NSMenuItem *quitItem =
			[[NSMenuItem alloc] initWithTitle:[NSString stringWithFormat:@"Quit %@", appName]
									   action:@selector(terminate:)
								keyEquivalent:@"q"];
		// Make sure it's Cmd+Q, not just 'q'
		[quitItem setKeyEquivalentModifierMask:NSEventModifierFlagCommand];

		[appMenu addItem:quitItem];
		[appMenuItem setSubmenu:appMenu];
		[quitItem release];
		[appMenu release];
		[appMenuItem release];
		[menubar release];
		// --- end menu setup ---

		NSRect frame = NSMakeRect(200, 200, 800, 600);
		NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable;
		NSWindow* window = [[NSWindow alloc] initWithContentRect:frame styleMask:style backing:NSBackingStoreBuffered defer:NO];

		[window setDelegate:delegate];
		[window setTitle:@"UbaVisualizer"];

		VisualizerCanvasView *view = [[VisualizerCanvasView alloc] initWithFrame:frame];
		[window setContentView:view];
		[window makeKeyAndOrderFront:nil];
		[NSApp activateIgnoringOtherApps:YES]; // Make sure app shows in Dock and gets focus
		g_visualizerMac->Init();
		[NSApp run];
	}
	return 0;
}
