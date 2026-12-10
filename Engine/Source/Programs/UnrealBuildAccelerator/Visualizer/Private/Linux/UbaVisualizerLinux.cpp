// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaVisualizerLinux.h"
#include "UbaVisualizer.h"
#include "UbaVisualizerMenu.h"
#include "UbaVisualizerBackendGL.h"
#include "UbaVisualizerLiveTest.h"
#include "UbaTraceChannel.h"
#include "UbaLogger.h"
#include "UbaVisualizerLinuxApi.h"
#include "UbaVisualizerIcon.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>
#include <poll.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

namespace uba
{
	namespace
	{
		class LinuxHost;
		int ReportX11Error(Display*, XErrorEvent* error)
		{
			// Xlib's default handler exits the process. A requestor window that
			// disappears mid clipboard transfer must not take the visualizer down.
			std::fprintf(stderr,"X11 error %u (request %u.%u) on resource 0x%lx\n",unsigned(error->error_code),
				unsigned(error->request_code),unsigned(error->minor_code),error->resourceid);
			return 0;
		}
		class LinuxView final : public Visualizer
		{
		public:
			LinuxView(VisualizerConfig& config, Logger& logger, VisualizerBackendGL& backend, LinuxHost& host);
			void Redraw(bool) override;
			void UpdateScrollbars(bool redraw) override;
			void PostNewTitle(const StringView& title) override;
			void StopUpdate() override {}
			bool HasFocus() const override;
			void GetFontMetrics(int& height, int& offset, int requested) override { height = requested; offset = 0; }
			bool UpdateSelection() override;
			void SchedulePanelAnimation(bool) override;
			void CopyTextToClipboard(const TString& text) override;
			void PaintEmptyScreen(PaintContext& context) override;
			void ExecutePlatformMenuCommand(u32 command) override;
			void MarkSettingsDirty() override;
			bool OpenHyperLink(const TString& url) override;
			bool OpenFile(const char* path, u32 replay);
			bool Click(POINT point, bool doubleClick);
			void Key(xkb_keysym_t key, const char* utf8, bool control, bool shift);
			// The Linux window has no native scrollbars, so the view draws a
			// vertical one beside the right edge whenever the content is taller
			// than the window (never in the active-work view, which fills the
			// height, matching the Windows host). It spans only the region that
			// scrolls, between the fixed summary and the timeline, and leaves a
			// strip at the edge so the window can still be resized there.
			static constexpr int ScrollbarWidth = 10, ScrollbarEdgeGap = 5, ScrollbarMinThumb = 24;
			int ScrollRegionTop() { return IsCompactView() ? GetSummaryHeight() : 0; }
			int ScrollRegionBottom() { return m_config.showTimeline && !m_traceView.sessions.empty() ? GetTimelineTop() : m_clientHeight; }
			RECT m_vScrollTrack = {}, m_vScrollThumb = {};
			int m_vScrollDragOffset = 0;
			bool m_vScrollDragging = false, m_vScrollHovered = false;
			bool HasVerticalScrollbar() const { return m_vScrollTrack.right > m_vScrollTrack.left; }
			bool HitVerticalScrollbar(POINT p) const;
			void UpdateVerticalScrollbar();
			void PaintVerticalScrollbar(PaintContext& context);
			bool PressVerticalScrollbar(POINT p);
			void DragVerticalScrollbar(POINT p);
			void ReleaseVerticalScrollbar();
			LinuxHost& host;
		};

		class LinuxHost
		{
		public:
			static constexpr int TitleHeight = 28;
			// Logical width of the resize band along each edge, and of the zone
			// at each corner that resizes in both directions.
			static constexpr int ResizeBorder = 8, ResizeCorner = 20;
			// Pointer shapes indexed by ResizeCursorIndex: the arrow, then the
			// eight resize handles row by row from the top-left corner, then the
			// hand shown over links and buttons. Each has
			// its core X cursor glyph, its _NET_WM_MOVERESIZE direction and the
			// X11-style and CSS-style names cursor themes use for it.
			struct CursorShape { unsigned xShape; long direction; const char* names[2]; };
			static constexpr int HandCursorIndex = 9;
			static constexpr CursorShape CursorShapes[10] = {
				{XC_left_ptr,XMoveResizeMove,{"left_ptr","default"}},
				{XC_top_left_corner,XMoveResizeSizeTopLeft,{"top_left_corner","nw-resize"}},
				{XC_top_side,XMoveResizeSizeTop,{"top_side","n-resize"}},
				{XC_top_right_corner,XMoveResizeSizeTopRight,{"top_right_corner","ne-resize"}},
				{XC_left_side,XMoveResizeSizeLeft,{"left_side","w-resize"}},
				{XC_right_side,XMoveResizeSizeRight,{"right_side","e-resize"}},
				{XC_bottom_left_corner,XMoveResizeSizeBottomLeft,{"bottom_left_corner","sw-resize"}},
				{XC_bottom_side,XMoveResizeSizeBottom,{"bottom_side","s-resize"}},
				{XC_bottom_right_corner,XMoveResizeSizeBottomRight,{"bottom_right_corner","se-resize"}},
				{XC_hand2,XMoveResizeMove,{"hand2","pointer"}}};
			const VisualizerLinuxOptions& options;
			VisualizerLinuxLibraries libraries; // Outlives every desktop object below.
			LoggerWithWriter logger{g_consoleLogWriter};
			wl_display* display = nullptr;
			wl_registry* registry = nullptr;
			wl_compositor* compositor = nullptr;
			wl_shm* shm = nullptr;
			wl_seat* seat = nullptr;
			wl_pointer* pointer = nullptr;
			wl_keyboard* keyboard = nullptr;
			wl_surface* surface = nullptr;
			wl_surface* cursorSurface = nullptr;
			wl_cursor_theme* cursorTheme = nullptr;
			xdg_wm_base* shell = nullptr;
			xdg_surface* shellSurface = nullptr;
			xdg_toplevel* toplevel = nullptr;
			wp_viewporter* viewporter = nullptr;
			wp_viewport* viewport = nullptr;
			wp_fractional_scale_manager_v1* scaleManager = nullptr;
			wp_fractional_scale_v1* fractionalScale = nullptr;
			wl_callback* frameCallback = nullptr;
			wl_data_device_manager* dataManager = nullptr;
			wl_data_device* dataDevice = nullptr;
			wl_data_source* clipboardSource = nullptr;
			xkb_context* xkbContext = nullptr;
			xkb_keymap* keymap = nullptr;
			xkb_state* keyState = nullptr;
			EGLDisplay eglDisplay = EGL_NO_DISPLAY;
			EGLContext eglContext = EGL_NO_CONTEXT;
			EGLSurface eglSurface = EGL_NO_SURFACE;
			wl_egl_window* eglWindow = nullptr;
			// X11 host. Only one of the two sets of objects is ever created.
			VisualizerLinuxDisplay displayServer = VisualizerLinuxDisplay::Wayland;
			bool useX11 = false;
			Display* xDisplay = nullptr;
			XWindow xWindow = 0;
			XColormap xColormap = 0;
			XCursor xCursors[10] = {};
			int xCursorIndex = -1, waylandCursorIndex = -1;
			u32 pointerEnterSerial = 0;
			XVisualInfo* xVisual = nullptr;
			XAtom xaWmProtocols = XNone, xaDeleteWindow = XNone, xaNetWmName = XNone, xaNetWmState = XNone;
			XAtom xaMaxVert = XNone, xaMaxHorz = XNone, xaMoveResize = XNone, xaMotifHints = XNone;
			XAtom xaUtf8 = XNone, xaClipboard = XNone, xaTargets = XNone, xaText = XNone;
			XAtom xaTextPlain = XNone, xaTextPlainUtf8 = XNone, xaTimestamp = XNone, xaSelectionTest = XNone, xaNetWmIcon = XNone;
			XTime xClipboardTime = XCurrentTime;
			XAtom xSelectionProperty = XNone;
			bool xSelectionNotified = false;
			XTime xTime = XCurrentTime;
			int xRootX = 0, xRootY = 0;
			int xPhysicalWidth = 0, xPhysicalHeight = 0, xRequestedWidth = 0, xRequestedHeight = 0;
			std::unique_ptr<VisualizerBackendGL> backend;
			std::unique_ptr<LinuxView> view;
			std::unique_ptr<TraceChannel> channel;
			std::unique_ptr<LinuxLiveTraceTest> liveTest;
			bool liveTestFinished = false;
			std::string title = "UbaVisualizer", clipboard;
			struct ClipboardWrite { int fd; std::string text; size_t offset = 0; };
			std::vector<ClipboardWrite> clipboardWrites;
			POINT point = {-1,-1}, dragPoint = {};
			float surfaceX = 0, surfaceY = 0, scale = 1;
			int width = 1500, height = 1000;
			int normalWidth = 1500, normalHeight = 1000;
			bool maximized = false, settingsDirty = false;
			int64_t settingsSaveAt = 0;
			u32 settingsSaveCount = 0;
			u32 serial = 0;
			bool configured = false, running = true, dirty = true, focused = false, dragging = false, failed = false;
			bool control = false, shift = false;
			bool leftDragPending = false, lastClickValid = false;
			u32 lastClickTime = 0;
			POINT lastClickPoint = {}, dragOrigin = {};
			Visualizer::HitTestResult lastClickTarget;
			struct WheelAxis { double distance = 0; int discrete = 0; bool hasDiscrete = false, stopped = false; };
			WheelAxis wheel[2];
			u32 wheelSource = WL_POINTER_AXIS_SOURCE_WHEEL;
			bool resizeFrame = false;
			int repeatRate = 0, repeatDelay = 0;
			u32 repeatKey = 0;
			struct Clock
			{
				using time_point = int64_t;
				static time_point now() { timespec ts{}; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec*1000+ts.tv_nsec/1000000; }
			};
			Clock::time_point nextRepeat{};
			unsigned frames = 0;

			explicit LinuxHost(const VisualizerLinuxOptions& o) : options(o) {}
			~LinuxHost()
			{
				liveTest.reset(); channel.reset(); view.reset(); backend.reset();
				for (auto& write : clipboardWrites) close(write.fd);
				if (eglDisplay != EGL_NO_DISPLAY)
				{
					eglMakeCurrent(eglDisplay,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
					if (eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay,eglSurface);
					if (eglContext != EGL_NO_CONTEXT) eglDestroyContext(eglDisplay,eglContext);
					eglTerminate(eglDisplay);
				}
				if (eglWindow) wl_egl_window_destroy(eglWindow);
				if (xDisplay)
				{
					for (XCursor cursor : xCursors) if (cursor) XFreeCursor(xDisplay,cursor);
					if (xWindow) XDestroyWindow(xDisplay,xWindow);
					if (xColormap) XFreeColormap(xDisplay,xColormap);
					if (xVisual) XFree(xVisual);
					XCloseDisplay(xDisplay);
				}
				if (frameCallback) wl_callback_destroy(frameCallback);
				if (clipboardSource) wl_data_source_destroy(clipboardSource);
				if (dataDevice) wl_data_device_release(dataDevice);
				if (dataManager) wl_data_device_manager_destroy(dataManager);
				if (cursorTheme) wl_cursor_theme_destroy(cursorTheme);
				if (cursorSurface) wl_surface_destroy(cursorSurface);
				if (pointer) wl_pointer_release(pointer);
				if (keyboard) wl_keyboard_release(keyboard);
				if (seat) wl_seat_release(seat);
				if (keyState) xkb_state_unref(keyState);
				if (keymap) xkb_keymap_unref(keymap);
				if (xkbContext) xkb_context_unref(xkbContext);
				if (fractionalScale) wp_fractional_scale_v1_destroy(fractionalScale);
				if (viewport) wp_viewport_destroy(viewport);
				if (scaleManager) wp_fractional_scale_manager_v1_destroy(scaleManager);
				if (viewporter) wp_viewporter_destroy(viewporter);
				if (toplevel) xdg_toplevel_destroy(toplevel);
				if (shellSurface) xdg_surface_destroy(shellSurface);
				if (surface) wl_surface_destroy(surface);
				if (shell) xdg_wm_base_destroy(shell);
				if (shm) wl_shm_destroy(shm);
				if (compositor) wl_compositor_destroy(compositor);
				if (registry) wl_registry_destroy(registry);
				if (display) wl_display_disconnect(display);
			}
			void Error(const char* text) { logger.Error(TC("%s"),text); failed = true; running = false; }
			bool CanWriteSettings() const
			{
				if(!options.settingsTest.empty())
					return options.settingsTest=="write"||options.settingsTest=="disable"||options.settingsTest=="manual"||options.settingsTest=="close";
				// Regression captures must never rewrite the source-tree fixture
				// configs or the user's default profile.
				return !options.smokeFrames&&!options.selfTest&&!options.liveTest;
			}
			void QueueSettingsSave()
			{
				settingsDirty=true;
				settingsSaveAt=view&&view->m_config.AutoSaveSettings&&CanWriteSettings()?Clock::now()+400:0;
			}
			bool SaveSettings(bool force, bool feedback = false)
			{
				if(!view||!CanWriteSettings())return true;
				if(!force&&(!settingsDirty||!view->m_config.AutoSaveSettings))return true;
				view->m_config.width=u32(normalWidth);
				view->m_config.height=u32(normalHeight);
				view->m_config.placementInPixels=false;
				view->m_config.maximized=maximized;
				bool ok=view->SaveConfig();
				settingsSaveAt=0; // On failure retry on the next edit/explicit save, not in a busy loop.
				if(ok){settingsDirty=false;++settingsSaveCount;}
				if(feedback||!ok)
				{
					view->m_zoomFeedbackText=ok?TC("Settings saved"):TC("Could not save settings (see console)");
					view->m_zoomFeedbackUntil=GetTime()+MsToTime(2500);
					dirty=true;
				}
				if(!ok)logger.Error(TC("Unable to save visualizer settings to %s"),view->m_config.filename.c_str());
				return ok;
			}
			std::string SettingsPath()
			{
				if(!options.config.empty())
				{
					if(options.config[0]=='/')return options.config;
					char cwd[PATH_MAX];
					if(!getcwd(cwd,sizeof(cwd))){Error("Cannot resolve the relative settings path");return {};}
					return std::string(cwd)+"/"+options.config;
				}
				const char* root=std::getenv("XDG_CONFIG_HOME");
				if(root&&root[0]=='/')return std::string(root)+"/UbaVisualizer/settings.toml";
				const char* home=std::getenv("HOME");
				if(home&&home[0]=='/')return std::string(home)+"/.config/UbaVisualizer/settings.toml";
				Error("Set HOME or an absolute XDG_CONFIG_HOME, or supply -config=/path/settings.toml");
				return {};
			}
			// Logical UI units to framebuffer pixels. On X11 the window itself is
			// sized in pixels, so the conversion also applies to window geometry.
			int ToPhysical(int logical) const { return std::max(1,int(std::round(float(logical)*scale))); }
			int ToLogical(int physical) const { return std::max(1,int(std::round(float(physical)/scale))); }
			float ToLogicalF(int physical) const { return float(physical)/scale; }
			// The window manager draws no frame around the client-drawn title bar,
			// so the outer band of the window is the resize handle, with larger
			// zones at the corners, like the invisible borders of other
			// client-decorated desktop windows. A maximized window has no handles.
			u32 ResizeEdgeAt(float x, float y) const
			{
				if(maximized)return XDG_TOPLEVEL_RESIZE_EDGE_NONE;
				const float border=float(ResizeBorder),corner=float(ResizeCorner),w=float(width),h=float(height);
				bool left=x<border,right=x>=w-border,top=y<border,bottom=y>=h-border;
				if(left||right){top=top||y<corner;bottom=bottom||y>=h-corner;}
				if(top||bottom){left=left||x<corner;right=right||x>=w-corner;}
				u32 edge=XDG_TOPLEVEL_RESIZE_EDGE_NONE;
				if(top)edge|=XDG_TOPLEVEL_RESIZE_EDGE_TOP;
				if(bottom)edge|=XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
				if(left)edge|=XDG_TOPLEVEL_RESIZE_EDGE_LEFT;
				if(right)edge|=XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
				return edge;
			}
			static int ResizeCursorIndex(u32 edge)
			{
				switch(edge)
				{
				case XDG_TOPLEVEL_RESIZE_EDGE_TOP|XDG_TOPLEVEL_RESIZE_EDGE_LEFT: return 1;
				case XDG_TOPLEVEL_RESIZE_EDGE_TOP: return 2;
				case XDG_TOPLEVEL_RESIZE_EDGE_TOP|XDG_TOPLEVEL_RESIZE_EDGE_RIGHT: return 3;
				case XDG_TOPLEVEL_RESIZE_EDGE_LEFT: return 4;
				case XDG_TOPLEVEL_RESIZE_EDGE_RIGHT: return 5;
				case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM|XDG_TOPLEVEL_RESIZE_EDGE_LEFT: return 6;
				case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM: return 7;
				case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM|XDG_TOPLEVEL_RESIZE_EDGE_RIGHT: return 8;
				default: return 0;
				}
			}
			static bool IsCorner(u32 edge)
			{
				return (edge&(XDG_TOPLEVEL_RESIZE_EDGE_TOP|XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM))&&(edge&(XDG_TOPLEVEL_RESIZE_EDGE_LEFT|XDG_TOPLEVEL_RESIZE_EDGE_RIGHT));
			}
			// The vertical scrollbar overlaps the inner part of the right resize
			// band; it wins there, while the strip outside it and the two
			// right-hand corners still resize.
			bool OverVerticalScrollbar(u32 edge) const
			{
				return view&&!IsCorner(edge)&&view->HitVerticalScrollbar(point);
			}
			// The pointer shape is the only visible hint that the frame exists,
			// so it follows the hovered handle whenever no in-window drag is on.
			int HoverCursorIndex() const
			{
				if(dragging||leftDragPending||(view&&view->m_vScrollDragging))return 0;
				u32 edge=ResizeEdgeAt(surfaceX,surfaceY);
				if(OverVerticalScrollbar(edge))return 0;
				if(int index=ResizeCursorIndex(edge))return index;
				return view&&view->m_mouseOverWindow&&view->IsClickableHovered()?HandCursorIndex:0;
			}
			void UpdateHoverCursor()
			{
				int index=HoverCursorIndex();
				if(useX11)SetX11Cursor(index);else SetWaylandCursor(index);
			}
			void SetX11Cursor(int index)
			{
				if(!xWindow||index==xCursorIndex)return;
				if(!xCursors[index])xCursors[index]=XCreateFontCursor(xDisplay,CursorShapes[index].xShape);
				if(!xCursors[index])return;
				XDefineCursor(xDisplay,xWindow,xCursors[index]);
				xCursorIndex=index;
			}
			void SetWaylandCursor(int index)
			{
				if(index==waylandCursorIndex||!pointer||!cursorSurface||!cursorTheme)return;
				auto lookup=[&](const CursorShape& shape)
				{
					for(const char* name:shape.names)
						if(auto* cursor=wl_cursor_theme_get_cursor(cursorTheme,name))
							if(cursor->image_count)return cursor;
					return static_cast<wl_cursor*>(nullptr);
				};
				// A theme without the shape gets the arrow rather than a stale handle.
				wl_cursor* cursor=lookup(CursorShapes[index]);
				if(!cursor)cursor=lookup(CursorShapes[0]);
				if(!cursor)return;
				auto* image=cursor->images[0];
				wl_pointer_set_cursor(pointer,pointerEnterSerial,cursorSurface,int(image->hotspot_x),int(image->hotspot_y));
				wl_surface_attach(cursorSurface,wl_cursor_image_get_buffer(image),0,0);
				wl_surface_damage(cursorSurface,0,0,INT_MAX,INT_MAX);wl_surface_commit(cursorSurface);
				waylandCursorIndex=index;
			}
			void Resize()
			{
				if (useX11)
				{
					if (!xWindow) return;
					// The X window is the framebuffer, so a size the code asked for
					// has to be requested from the server. Comparing against the last
					// requested or configured pixel size keeps rounding from starting
					// a request loop, and still sends a request that only differs
					// from an earlier one whose configure has not arrived yet.
					int physicalWidth=ToPhysical(width),physicalHeight=ToPhysical(height);
					if (physicalWidth!=xRequestedWidth||physicalHeight!=xRequestedHeight)
					{
						xRequestedWidth=physicalWidth;xRequestedHeight=physicalHeight;
						XResizeWindow(xDisplay,xWindow,unsigned(physicalWidth),unsigned(physicalHeight));
					}
				}
				else
				{
					if (!eglWindow) return;
					wl_egl_window_resize(eglWindow,ToPhysical(width),ToPhysical(height),0,0);
					if (viewport) wp_viewport_set_destination(viewport,width,height);
				}
				if (backend)
				{
					backend->SetScale(scale); backend->Resize(width,height);
					view->m_clientWidth = width; view->m_clientHeight = height-TitleHeight;
					view->RecalculateLayout(); view->UpdateScrollbars(false);
					if(!maximized)
					{
						normalWidth=width;normalHeight=height;
						if(view->m_config.width!=u32(width)||view->m_config.height!=u32(height))
						{
							view->m_config.width=u32(width);view->m_config.height=u32(height);
							QueueSettingsSave();
						}
					}
				}
				dirty = true;
				resizeFrame = true;
			}
			void SetTitle(const StringView& text)
			{
				title.assign(text.data,text.count);
				if (useX11) SetX11Title();
				else if (toplevel) xdg_toplevel_set_title(toplevel,title.c_str());
				dirty = true;
			}
			void SetClipboard(const TString& text)
			{
				if (useX11) { SetX11Clipboard(text); return; }
				if (!dataDevice || !serial) { logger.Warning(TC("Clipboard unavailable without a seat/input serial")); return; }
				if (clipboardSource) wl_data_source_destroy(clipboardSource);
				clipboard.assign(text.data(),size_t(text.size()));
				clipboardSource = wl_data_device_manager_create_data_source(dataManager);
				static const wl_data_source_listener listener = {
					[](void*,wl_data_source*,const char*){},
					[](void* data,wl_data_source*,const char*,int32_t fd)
					{
						auto& h = *static_cast<LinuxHost*>(data);
						int flags = fcntl(fd,F_GETFL);
						if (h.clipboardWrites.size() >= 8 || flags < 0 || fcntl(fd,F_SETFL,flags|O_NONBLOCK) < 0) { close(fd); return; }
						h.clipboardWrites.push_back({fd,h.clipboard});
					},
					[](void* data,wl_data_source* source)
					{
						auto& h = *static_cast<LinuxHost*>(data);
						if (h.clipboardSource == source) h.clipboardSource = nullptr;
						wl_data_source_destroy(source);
					}, nullptr,nullptr,nullptr};
				wl_data_source_add_listener(clipboardSource,&listener,this);
				wl_data_source_offer(clipboardSource,"text/plain;charset=utf-8");
				wl_data_source_offer(clipboardSource,"text/plain");
				wl_data_device_set_selection(dataDevice,clipboardSource,serial);
			}
			void Motion(wl_fixed_t x, wl_fixed_t y) { MotionAt(float(wl_fixed_to_double(x)),float(wl_fixed_to_double(y))); }
			void MotionAt(float x, float y)
			{
				surfaceX = x; surfaceY = y;
				POINT next{int(surfaceX),int(surfaceY)-TitleHeight};
				if (lastClickValid && (std::abs(next.x-lastClickPoint.x)>4 || std::abs(next.y-lastClickPoint.y)>4)) lastClickValid=false;
				if (view)
				{
					backend->SetCursor(next);
					if (next.x!=point.x || next.y!=point.y) view->EndScrollZoomGesture();
					if (leftDragPending && (std::abs(next.x-dragOrigin.x)>4 || std::abs(next.y-dragOrigin.y)>4))
					{
						leftDragPending=false;dragging=true;lastClickValid=false;
					}
					if (view->m_vScrollDragging) view->DragVerticalScrollbar(next);
					else if (dragging) view->PanView(float(next.x-dragPoint.x),float(next.y-dragPoint.y));
					else if (!view->UpdateTooltipInteraction(next)) { view->UpdateContextMenuHover(next); view->Visualizer::UpdateSelection(next); }
					dragPoint = next;
					view->m_mouseOverWindow = next.y >= 0;
					view->m_vScrollHovered = view->m_vScrollDragging || OverVerticalScrollbar(ResizeEdgeAt(surfaceX,surfaceY));
				}
				point = next; dirty = true;
				UpdateHoverCursor();
			}
			void PointerButton(u32 eventSerial, u32 time, u32 button, u32 state)
			{
				serial=eventSerial;
				if(!view)return;
				if(state==WL_POINTER_BUTTON_STATE_RELEASED)
				{
					if(button==0x110){leftDragPending=false;view->ReleaseVerticalScrollbar();view->EndTooltipSelection(point);}
					if(button==0x110 || button==0x112)dragging=false;
					UpdateHoverCursor();
					dirty=true;return;
				}
				// The frame wins over the title bar, so the top corners resize.
				if(button==0x110)
				{
					u32 edge=ResizeEdgeAt(surfaceX,surfaceY);
					if(OverVerticalScrollbar(edge)&&view->PressVerticalScrollbar(point))
					{
						lastClickValid=false;leftDragPending=false;dirty=true;return;
					}
					if(edge)
					{
						lastClickValid=false;
						BeginWindowResize(edge,eventSerial);return;
					}
				}
				if(surfaceY<TitleHeight)
				{
					lastClickValid=false;
					if(button==0x110)
					{
						if(surfaceX>=float(width-32))running=false;
						else if(surfaceX>=float(width-64))ToggleMaximized();
						else BeginWindowMove(eventSerial);
					}
					return;
				}
				if(button==0x110)
				{
					Visualizer::HitTestResult target;
					auto* context=backend->CreateContext(view->m_clientWidth,view->m_clientHeight);
					view->HitTest(target,*context,point);
					backend->DeleteContext(context);
					bool sameTarget=target.processSelected==lastClickTarget.processSelected && target.processLocation==lastClickTarget.processLocation &&
						target.sessionSelectedIndex==lastClickTarget.sessionSelectedIndex && target.sessionInfoSelected==lastClickTarget.sessionInfoSelected &&
						target.workSelected==lastClickTarget.workSelected && target.workTrack==lastClickTarget.workTrack && target.workIndex==lastClickTarget.workIndex &&
						target.errorsSelected==lastClickTarget.errorsSelected && target.statsSelected==lastClickTarget.statsSelected &&
						target.activeProcessGraphSelected==lastClickTarget.activeProcessGraphSelected;
					bool doubleClick=lastClickValid && u32(time-lastClickTime)<=400 &&
						std::abs(point.x-lastClickPoint.x)<=4 && std::abs(point.y-lastClickPoint.y)<=4 && sameTarget;
					lastClickTime=time;lastClickPoint=point;lastClickTarget=target;lastClickValid=!doubleClick;
					bool consumed=view->Click(point,doubleClick);
					if(consumed)lastClickValid=false;
					leftDragPending=!consumed && !view->m_selectionPinned;
					dragOrigin=dragPoint=point;
				}
				else
				{
					lastClickValid=false;
					if(button==0x112 && !view->m_selectionPinned){dragging=true;dragPoint=point;}
					else if(button==0x111)view->OpenContextMenu(point);
				}
				dirty=true;
			}
			void WheelDistance(u32 axis, wl_fixed_t value)
			{
				if(axis<2)wheel[axis].distance+=wl_fixed_to_double(value);
			}
			void WheelDiscrete(u32 axis, int32_t steps)
			{
				if(axis<2){wheel[axis].discrete+=steps;wheel[axis].hasDiscrete=true;}
			}
			void WheelFrame()
			{
				if(!view){wheel[0]={};wheel[1]={};return;}
				// axis_discrete supplements axis; do not count one detent twice.
				// Zoom/cards take 120-unit detents, plain panning takes UI pixels.
				bool canonical=control || shift || view->m_selectionPinned || view->m_config.ScaleHorizontalWithScrollWheel;
				auto delta=[&](u32 axis)
				{
					auto& a=wheel[axis];
					if(a.hasDiscrete)return -float(a.discrete)*(canonical?120.f:40.f);
					bool mouse=wheelSource==WL_POINTER_AXIS_SOURCE_WHEEL || wheelSource==WL_POINTER_AXIS_SOURCE_WHEEL_TILT;
					return -float(a.distance)*(canonical?12.f:mouse?4.f:1.f);
				};
				float dx=delta(WL_POINTER_AXIS_HORIZONTAL_SCROLL),dy=delta(WL_POINTER_AXIS_VERTICAL_SCROLL);
				if(dx!=0 || dy!=0)
				{
					if(view->HandleScroll(point,dx,dy,control,shift))view->MarkSettingsDirty();
					dirty=true;
				}
				if(wheel[0].stopped || wheel[1].stopped)view->EndScrollZoomGesture();
				wheel[0]={};wheel[1]={};
			}
			// The client-drawn title bar asks the window manager to take over, which
			// is a compositor request on Wayland and an EWMH root message on X11.
			void ToggleMaximized()
			{
				if(useX11){SendX11RootMessage(xaNetWmState,XNetWmStateToggle,long(xaMaxVert),long(xaMaxHorz),1,0);XFlush(xDisplay);return;}
				if(toplevel)xdg_toplevel_set_maximized(toplevel);
			}
			void RequestMaximized()
			{
				if(useX11){SendX11RootMessage(xaNetWmState,XNetWmStateAdd,long(xaMaxVert),long(xaMaxHorz),1,0);XFlush(xDisplay);return;}
				if(toplevel)xdg_toplevel_set_maximized(toplevel);
			}
			void BeginWindowMove(u32 eventSerial)
			{
				if(useX11){BeginX11MoveResize(XMoveResizeMove);return;}
				if(toplevel&&seat)xdg_toplevel_move(toplevel,seat,eventSerial);
			}
			void BeginWindowResize(u32 edge, u32 eventSerial)
			{
				if(useX11)
				{
					if(int index=ResizeCursorIndex(edge))BeginX11MoveResize(CursorShapes[index].direction);
					return;
				}
				if(toplevel&&seat)xdg_toplevel_resize(toplevel,seat,eventSerial,edge);
			}
			void FlushClipboard()
			{
				for (auto it = clipboardWrites.begin(); it != clipboardWrites.end();)
				{
					bool done = false;
					// A slow or abandoned paste target must never block the UI thread.
					while (it->offset < it->text.size())
					{
						ssize_t n = write(it->fd,it->text.data()+it->offset,it->text.size()-it->offset);
						if (n > 0) it->offset += size_t(n);
						else if (n < 0 && errno == EINTR) continue;
						else { done = !(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)); break; }
					}
					if (done || it->offset == it->text.size()) { close(it->fd); it=clipboardWrites.erase(it); }
					else ++it;
				}
			}
			void Key(u32 key)
			{
				if (!view || !keyState) return;
				char text[64] = {};
				xkb_state_key_get_utf8(keyState,key+8,text,sizeof(text));
				view->Key(xkb_state_key_get_one_sym(keyState,key+8),text,control,shift);
				dirty = true;
			}
			void SetupSeat(u32 capabilities)
			{
				if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !pointer)
				{
					pointer = wl_seat_get_pointer(seat);
					static const wl_pointer_listener listener = {
						[](void* data,wl_pointer*,u32 s,wl_surface*,wl_fixed_t x,wl_fixed_t y)
						{
							auto& h = *static_cast<LinuxHost*>(data); h.serial = s;
							// The compositor resets the cursor on entry; the motion sets
							// it again for the handle or interior under the pointer.
							h.pointerEnterSerial = s; h.waylandCursorIndex = -1;
							h.Motion(x,y);
						},
						[](void* data,wl_pointer*,u32,wl_surface*)
						{
							auto& h = *static_cast<LinuxHost*>(data);
							h.dragging = h.leftDragPending = h.lastClickValid = false;
							if (h.view) { h.view->ReleaseVerticalScrollbar(); h.view->EndScrollZoomGesture(); h.view->m_mouseOverWindow=false; if (!h.view->m_selectionPinned) h.view->Unselect(); }
							h.dirty = true;
						},
						[](void* data,wl_pointer*,u32,wl_fixed_t x,wl_fixed_t y){static_cast<LinuxHost*>(data)->Motion(x,y);},
						[](void* data,wl_pointer*,u32 s,u32 time,u32 button,u32 state){static_cast<LinuxHost*>(data)->PointerButton(s,time,button,state);},
						[](void* data,wl_pointer*,u32,u32 axis,wl_fixed_t value)
						{
							static_cast<LinuxHost*>(data)->WheelDistance(axis,value);
						},
						[](void* data,wl_pointer*){static_cast<LinuxHost*>(data)->WheelFrame();},
						[](void* data,wl_pointer*,u32 source){static_cast<LinuxHost*>(data)->wheelSource=source;},
						[](void* data,wl_pointer*,u32,u32 axis){if(axis<2)static_cast<LinuxHost*>(data)->wheel[axis].stopped=true;},
						[](void* data,wl_pointer*,u32 axis,int32_t steps){static_cast<LinuxHost*>(data)->WheelDiscrete(axis,steps);}};
					wl_pointer_add_listener(pointer,&listener,this);
				}
				else if (!(capabilities & WL_SEAT_CAPABILITY_POINTER) && pointer) { wl_pointer_release(pointer); pointer=nullptr; dragging=false; }
				if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && !keyboard)
				{
					keyboard=wl_seat_get_keyboard(seat);
					static const wl_keyboard_listener listener={
						[](void* data,wl_keyboard*,u32 format,int32_t fd,u32 size)
						{
							auto& h=*static_cast<LinuxHost*>(data);
							if(format!=WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || !size || size>16*1024*1024){close(fd);return;}
							void* map=mmap(nullptr,size,PROT_READ,MAP_PRIVATE,fd,0); close(fd);
							if(map==MAP_FAILED)return;
							xkb_keymap* km=nullptr;
							if(static_cast<char*>(map)[size-1]==0) km=xkb_keymap_new_from_string(h.xkbContext,static_cast<char*>(map),XKB_KEYMAP_FORMAT_TEXT_V1,XKB_KEYMAP_COMPILE_NO_FLAGS);
							munmap(map,size);
							if(!km)return;
							xkb_state* state=xkb_state_new(km);
							if(!state){xkb_keymap_unref(km);return;}
							if(h.keyState)xkb_state_unref(h.keyState); if(h.keymap)xkb_keymap_unref(h.keymap);
							h.keymap=km; h.keyState=state;
						},
						[](void* data,wl_keyboard*,u32,wl_surface*,wl_array*){static_cast<LinuxHost*>(data)->focused=true;},
						[](void* data,wl_keyboard*,u32,wl_surface*){auto& h=*static_cast<LinuxHost*>(data);h.focused=false;h.repeatKey=0;h.control=h.shift=false;},
						[](void* data,wl_keyboard*,u32 s,u32,u32 key,u32 state)
						{
							auto& h=*static_cast<LinuxHost*>(data);h.serial=s;
							if(state==WL_KEYBOARD_KEY_STATE_PRESSED)
							{
								h.Key(key);
								if(h.keymap && h.repeatRate>0 && xkb_keymap_key_repeats(h.keymap,key+8))
								{h.repeatKey=key+1;h.nextRepeat=Clock::now()+h.repeatDelay;}
							}
							else if(h.repeatKey==key+1)h.repeatKey=0;
						},
						[](void* data,wl_keyboard*,u32,u32 depressed,u32 latched,u32 locked,u32 group)
						{
							auto& h=*static_cast<LinuxHost*>(data);if(!h.keyState)return;
							xkb_state_update_mask(h.keyState,depressed,latched,locked,0,0,group);
							h.control=xkb_state_mod_name_is_active(h.keyState,XKB_MOD_NAME_CTRL,XKB_STATE_MODS_EFFECTIVE)>0;
							h.shift=xkb_state_mod_name_is_active(h.keyState,XKB_MOD_NAME_SHIFT,XKB_STATE_MODS_EFFECTIVE)>0;
						},
						[](void* data,wl_keyboard*,int32_t rate,int32_t delay){auto& h=*static_cast<LinuxHost*>(data);h.repeatRate=std::max(0,rate);h.repeatDelay=std::max(0,delay);}};
					wl_keyboard_add_listener(keyboard,&listener,this);
				}
				else if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && keyboard) {wl_keyboard_release(keyboard);keyboard=nullptr;repeatKey=0;}
			}
			void SendX11RootMessage(XAtom type, long a, long b, long c, long d, long e)
			{
				XEvent event{};
				auto& message=reinterpret_cast<XClientMessageEvent&>(event);
				message.type=XClientMessage;message.display=xDisplay;message.window=xWindow;
				message.message_type=type;message.format=32;
				message.data.l[0]=a;message.data.l[1]=b;message.data.l[2]=c;message.data.l[3]=d;message.data.l[4]=e;
				XSendEvent(xDisplay,XRootWindow(xDisplay,xVisual->screen),0,XSubstructureNotifyMask|XSubstructureRedirectMask,&event);
			}
			void BeginX11MoveResize(long direction)
			{
				// The window manager takes over the pointer for the whole drag, so
				// the in-window drag state must not stay armed behind it.
				XUngrabPointer(xDisplay,XCurrentTime);
				SendX11RootMessage(xaMoveResize,xRootX,xRootY,direction,1,1);
				XFlush(xDisplay);
				dragging=leftDragPending=lastClickValid=false;
			}
			// Without a .desktop file the shell falls back to the window's own
			// icon, so publish the embedded Windows .ico as _NET_WM_ICON.
			void SetX11Icon()
			{
				const unsigned char* file=UbaVisualizerIconFile;
				const size_t size=sizeof(UbaVisualizerIconFile);
				auto read16=[](const unsigned char* p){return unsigned(p[0])|unsigned(p[1])<<8;};
				auto read32=[&](const unsigned char* p){return read16(p)|read16(p+2)<<16;};
				if(size<6)return;
				std::vector<long> data;
				unsigned count=read16(file+4);
				for(unsigned i=0;i<count;++i)
				{
					// ICONDIR header, then 16-byte ICONDIRENTRY records pointing at
					// either a PNG or a BITMAPINFOHEADER DIB whose height counts the
					// color and mask planes together. Only uncompressed 32-bit DIBs
					// are used; the alpha channel makes the mask plane redundant.
					const unsigned char* entry=file+6+16*i;
					if(size_t(entry-file)+16>size)break;
					size_t bytes=read32(entry+8),offset=read32(entry+12);
					if(offset>size||bytes>size-offset||bytes<40)continue;
					const unsigned char* dib=file+offset;
					if(read32(dib)!=40||read16(dib+14)!=32||read32(dib+16)!=0)continue;
					int iconWidth=int(read32(dib+4)),iconHeight=int(read32(dib+8))/2;
					if(iconWidth<=0||iconHeight<=0||iconWidth>256||iconHeight>256||40+size_t(iconWidth)*size_t(iconHeight)*4>bytes)continue;
					data.push_back(iconWidth);data.push_back(iconHeight);
					for(int y=0;y<iconHeight;++y)
					{
						// DIB rows are bottom-up BGRA; _NET_WM_ICON wants top-down ARGB.
						const unsigned char* row=dib+40+size_t(iconHeight-1-y)*size_t(iconWidth)*4;
						for(int x=0;x<iconWidth;++x,row+=4)
							data.push_back(long(unsigned(row[3])<<24|unsigned(row[2])<<16|unsigned(row[1])<<8|unsigned(row[0])));
					}
				}
				if(data.empty())return;
				XChangeProperty(xDisplay,xWindow,xaNetWmIcon,XA_CARDINAL,32,XPropModeReplace,
					reinterpret_cast<const unsigned char*>(data.data()),int(data.size()));
			}
			bool TestX11Icon()
			{
				XAtom type=XNone;int format=0;unsigned long items=0,remaining=0;unsigned char* data=nullptr;
				bool ok=XGetWindowProperty(xDisplay,xWindow,xaNetWmIcon,0,1<<18,0,XA_CARDINAL,&type,&format,&items,&remaining,&data)==0
					&&data&&format==32&&type==XA_CARDINAL&&remaining==0;
				unsigned long largest=0,i=0;
				if(ok)
				{
					// Every (width, height, pixels) run must be complete, and the
					// icon must include a size the shell can show without upscaling
					// beyond recognition.
					auto* values=reinterpret_cast<const long*>(data);
					while(i+2<=items)
					{
						unsigned long w=(unsigned long)values[i]&0xffffffffu,h=(unsigned long)values[i+1]&0xffffffffu;
						if(!w||!h||w*h>items-i-2){ok=false;break;}
						largest=std::max(largest,w);i+=2+w*h;
					}
					ok=ok&&i==items&&largest>=32;
				}
				if(data)XFree(data);
				if(!ok){Error("Regression: _NET_WM_ICON must carry complete icon images, at least 32 pixels wide");return false;}
				logger.Info(TC("PASS: X11 window icon published as _NET_WM_ICON (largest %lu px)"),largest);
				return true;
			}
			void SetX11Title()
			{
				if(!xWindow)return;
				XStoreName(xDisplay,xWindow,title.c_str());
				XChangeProperty(xDisplay,xWindow,xaNetWmName,xaUtf8,8,XPropModeReplace,
					reinterpret_cast<const unsigned char*>(title.c_str()),int(title.size()));
			}
			void RefreshX11MaximizedState()
			{
				XAtom actualType=XNone;int actualFormat=0;unsigned long items=0,remaining=0;unsigned char* data=nullptr;
				if(XGetWindowProperty(xDisplay,xWindow,xaNetWmState,0,64,0,XA_ATOM,&actualType,&actualFormat,&items,&remaining,&data)!=0)return;
				bool vertical=false,horizontal=false;
				if(data&&actualFormat==32)
				{
					auto* states=reinterpret_cast<const XAtom*>(data);
					for(unsigned long i=0;i<items;++i)
					{
						if(states[i]==xaMaxVert)vertical=true;
						else if(states[i]==xaMaxHorz)horizontal=true;
					}
				}
				if(data)XFree(data);
				bool wasMaximized=maximized;
				maximized=vertical&&horizontal;
				if(!maximized){normalWidth=width;normalHeight=height;}
				if(maximized!=wasMaximized)QueueSettingsSave();
			}
			void SetX11Clipboard(const TString& text)
			{
				// XChangeProperty delivers the value in a single request; an INCR
				// transfer is not implemented, so refuse rather than truncate.
				long units=XExtendedMaxRequestSize(xDisplay);
				if(units<=0)units=XMaxRequestSize(xDisplay);
				size_t maximum=size_t(std::max<long>(0,units))*4;
				maximum=maximum>4096?maximum-4096:0;
				if(text.size()>maximum)
				{
					logger.Warning(TC("Selection of %u bytes exceeds the X server limit of %u bytes; nothing was copied"),
						unsigned(text.size()),unsigned(maximum));
					return;
				}
				clipboard.assign(text.data(),size_t(text.size()));
				xClipboardTime=xTime;
				XSetSelectionOwner(xDisplay,xaClipboard,xWindow,xTime);
				if(XGetSelectionOwner(xDisplay,xaClipboard)!=xWindow)
				{
					clipboard.clear();
					logger.Warning(TC("The X server refused clipboard ownership"));
				}
			}
			void AnswerX11SelectionRequest(const XSelectionRequestEvent& request)
			{
				// A requestor from before ICCCM 2.0 leaves property unset.
				XAtom property=request.property?request.property:request.target;
				bool answered=false;
				if(request.selection==xaClipboard)
				{
					if(request.target==xaTargets)
					{
						XAtom targets[]={xaTargets,xaTimestamp,xaUtf8,xaTextPlainUtf8,xaTextPlain,xaText,XA_STRING};
						XChangeProperty(xDisplay,request.requestor,property,XA_ATOM,32,XPropModeReplace,
							reinterpret_cast<const unsigned char*>(targets),int(sizeof(targets)/sizeof(targets[0])));
						answered=true;
					}
					else if(request.target==xaTimestamp)
					{
						// ICCCM: clipboard managers ask when ownership was taken.
						long timestamp=long(xClipboardTime);
						XChangeProperty(xDisplay,request.requestor,property,XA_INTEGER,32,XPropModeReplace,
							reinterpret_cast<const unsigned char*>(&timestamp),1);
						answered=true;
					}
					else if(request.target==xaUtf8||request.target==xaTextPlainUtf8||request.target==xaTextPlain||
						request.target==xaText||request.target==XA_STRING)
					{
						XChangeProperty(xDisplay,request.requestor,property,request.target,8,XPropModeReplace,
							reinterpret_cast<const unsigned char*>(clipboard.data()),int(clipboard.size()));
						answered=true;
					}
				}
				XEvent event{};
				auto& notify=reinterpret_cast<XSelectionEvent&>(event);
				notify.type=XSelectionNotify;notify.display=xDisplay;notify.requestor=request.requestor;
				notify.selection=request.selection;notify.target=request.target;
				notify.property=answered?property:XNone;notify.time=request.time;
				XSendEvent(xDisplay,request.requestor,0,0,&event);
				XFlush(xDisplay);
			}
			void UpdateX11Modifiers(unsigned state)
			{
				control=(state&XControlMask)!=0;
				shift=(state&XShiftMask)!=0;
			}
			void HandleX11Key(XKeyEvent& key)
			{
				// The state is the modifier set before this key, which is what a
				// Ctrl/Shift chord needs, and the time is what taking the clipboard
				// selection has to quote instead of CurrentTime.
				xTime=key.time;
				UpdateX11Modifiers(key.state);
				if(!view)return;
				char latin1[32]={};
				XKeySym keysym=0;
				int count=XLookupString(&key,latin1,int(sizeof(latin1)),&keysym,nullptr);
				// XLookupString produces Latin-1 without an input method; the shared
				// view takes UTF-8. X11 and xkbcommon keysym values are identical.
				char text[80]={};
				size_t out=0;
				for(int i=0;i<count&&out+2<sizeof(text);++i)
				{
					auto c=static_cast<unsigned char>(latin1[i]);
					if(c<0x80)text[out++]=char(c);
					else {text[out++]=char(0xc0|(c>>6));text[out++]=char(0x80|(c&0x3f));}
				}
				view->Key(xkb_keysym_t(keysym),text,control,shift);
				dirty=true;
			}
			void HandleX11Event(XEvent& event)
			{
				switch(event.type)
				{
				case XConfigureNotify:
				{
					auto& configure=reinterpret_cast<XConfigureEvent&>(event);
					configured=true;
					// The window manager's answer is the truth from here on, whatever
					// was asked for; a later logical change requests again as needed.
					xPhysicalWidth=xRequestedWidth=configure.width;xPhysicalHeight=xRequestedHeight=configure.height;
					int logicalWidth=ToLogical(configure.width),logicalHeight=ToLogical(configure.height);
					if(logicalWidth!=width||logicalHeight!=height)
					{
						// EWMH does not order _NET_WM_STATE against this event, so the state is read now rather than trusting the last PropertyNotify
						RefreshX11MaximizedState();
						width=logicalWidth;height=logicalHeight;
						if(!maximized){normalWidth=width;normalHeight=height;}
						Resize();
					}
					break;
				}
				case XMapNotify: configured=true; dirty=true; break;
				case XExpose: dirty=true; break;
				case XFocusIn: focused=true; break;
				case XFocusOut: focused=false; control=shift=false; break;
				case XLeaveNotify:
				{
					dragging=leftDragPending=lastClickValid=false;
					// The scrollbar hugs the right edge, so a thumb drag easily drifts
					// out of the window. The implicit grab keeps delivering motion and
					// the release while the button stays down, so keep that drag.
					bool held=(reinterpret_cast<XCrossingEvent&>(event).state&XButton1Mask)!=0;
					if(view)
					{
						if(!held)view->ReleaseVerticalScrollbar();
						view->EndScrollZoomGesture();view->m_mouseOverWindow=false;if(!view->m_selectionPinned)view->Unselect();
					}
					dirty=true;
					break;
				}
				case XMotionNotify:
				{
					auto& motion=reinterpret_cast<XMotionEvent&>(event);
					xTime=motion.time;xRootX=motion.x_root;xRootY=motion.y_root;
					UpdateX11Modifiers(motion.state);
					MotionAt(ToLogicalF(motion.x),ToLogicalF(motion.y));
					break;
				}
				case XButtonPress:
				case XButtonRelease:
				{
					auto& button=reinterpret_cast<XButtonEvent&>(event);
					xTime=button.time;xRootX=button.x_root;xRootY=button.y_root;
					UpdateX11Modifiers(button.state);
					MotionAt(ToLogicalF(button.x),ToLogicalF(button.y));
					if(button.button>=4&&button.button<=7)
					{
						// Core X11 reports wheel detents as presses of buttons 4-7.
						if(event.type==XButtonPress)
						{
							wheelSource=WL_POINTER_AXIS_SOURCE_WHEEL;
							WheelDiscrete(button.button<6?WL_POINTER_AXIS_VERTICAL_SCROLL:WL_POINTER_AXIS_HORIZONTAL_SCROLL,
								button.button==4||button.button==6?-1:1);
							WheelFrame();
						}
						break;
					}
					u32 code=button.button==1?0x110u:button.button==2?0x112u:button.button==3?0x111u:0u;
					if(!code)break;
					PointerButton(u32(button.serial),u32(button.time),code,
						event.type==XButtonPress?WL_POINTER_BUTTON_STATE_PRESSED:WL_POINTER_BUTTON_STATE_RELEASED);
					break;
				}
				case XKeyPress: HandleX11Key(reinterpret_cast<XKeyEvent&>(event)); break;
				case XMappingNotify: XRefreshKeyboardMapping(&event); break;
				case XPropertyNotify:
					if(reinterpret_cast<XPropertyEvent&>(event).atom==xaNetWmState)RefreshX11MaximizedState();
					break;
				case XClientMessage:
				{
					auto& message=reinterpret_cast<XClientMessageEvent&>(event);
					if(message.message_type==xaWmProtocols&&XAtom(message.data.l[0])==xaDeleteWindow)running=false;
					break;
				}
				case XSelectionRequest: AnswerX11SelectionRequest(reinterpret_cast<XSelectionRequestEvent&>(event)); break;
				case XSelectionClear: clipboard.clear(); break;
				case XSelectionNotify:
					// Only the clipboard regression asks for a selection.
					xSelectionProperty=reinterpret_cast<XSelectionEvent&>(event).property;
					xSelectionNotified=true;
					break;
				default: break;
				}
			}
			// Dispatches every queued X event, first waiting up to timeoutMs (-1
			// blocks) for one to arrive. Returns false only on a real failure.
			bool PumpX11(int timeoutMs)
			{
				XFlush(xDisplay);
				if(timeoutMs&&!XPending(xDisplay))
				{
					pollfd fd{XConnectionNumber(xDisplay),POLLIN,0};
					int ready=poll(&fd,1,timeoutMs);
					if(ready<0&&errno!=EINTR){Error("X11 poll failed");return false;}
					if(ready>0&&(fd.revents&(POLLERR|POLLHUP|POLLNVAL))){Error("X11 connection lost");return false;}
				}
				while(running&&XPending(xDisplay)>0)
				{
					XEvent event;
					XNextEvent(xDisplay,&event);
					HandleX11Event(event);
				}
				return !failed;
			}
			// Asks the X server for our own clipboard selection and reads the answer
			// back, which exercises the same path an external paste target uses.
			bool RequestX11Selection(XAtom target, std::vector<u8>& value, XAtom& type, int& format)
			{
				xSelectionNotified=false;xSelectionProperty=XNone;
				XDeleteProperty(xDisplay,xWindow,xaSelectionTest);
				XConvertSelection(xDisplay,xaClipboard,target,xaSelectionTest,xWindow,xTime);
				for(auto deadline=Clock::now()+2000;!xSelectionNotified&&Clock::now()<deadline;)
					if(!PumpX11(50))return false;
				if(!xSelectionNotified||xSelectionProperty==XNone){Error("X11 selection request was not answered");return false;}
				XAtom actualType=XNone;unsigned long items=0,remaining=0;unsigned char* data=nullptr;
				int actualFormat=0;
				if(XGetWindowProperty(xDisplay,xWindow,xSelectionProperty,0,1<<16,1,XNone,
					&actualType,&actualFormat,&items,&remaining,&data)!=0||!data)
				{Error("X11 selection answer could not be read back");return false;}
				size_t unit=actualFormat==8?1:actualFormat==16?2:8;
				value.assign(data,data+items*unit);
				type=actualType;format=actualFormat;
				XFree(data);
				return remaining==0;
			}
			bool TestX11Clipboard()
			{
				// Two-byte UTF-8 proves the transfer is 8-bit clean, not Latin-1.
				const char* expected="uba-x11-clipboard-r\xc3\xa9gression";
				SetClipboard(TString(expected));
				if(XGetSelectionOwner(xDisplay,xaClipboard)!=xWindow){Error("X11 clipboard ownership was not taken");return false;}
				std::vector<u8> value;XAtom type=XNone;int format=0;
				if(!RequestX11Selection(xaTargets,value,type,format))return false;
				bool utf8=false,string=false;
				if(type==XA_ATOM&&format==32)
					for(size_t i=0;i+sizeof(XAtom)<=value.size();i+=sizeof(XAtom))
					{
						XAtom advertised;std::memcpy(&advertised,value.data()+i,sizeof(advertised));
						if(advertised==xaUtf8)utf8=true; else if(advertised==XA_STRING)string=true;
					}
				if(!utf8||!string){Error("X11 TARGETS must advertise UTF8_STRING and STRING");return false;}
				if(!RequestX11Selection(xaTimestamp,value,type,format))return false;
				if(type!=XA_INTEGER||format!=32){Error("X11 TIMESTAMP must answer with a 32-bit integer");return false;}
				for(XAtom target:{xaUtf8,XAtom(XA_STRING),xaTextPlainUtf8})
				{
					if(!RequestX11Selection(target,value,type,format))return false;
					if(format!=8||value.size()!=std::strlen(expected)||std::memcmp(value.data(),expected,value.size())!=0)
					{Error("X11 clipboard returned different bytes than were copied");return false;}
				}
				// A target nobody offers must be refused, not answered with junk.
				xSelectionNotified=false;xSelectionProperty=XNone;
				XConvertSelection(xDisplay,xaClipboard,xaMotifHints,xaSelectionTest,xWindow,xTime);
				for(auto deadline=Clock::now()+2000;!xSelectionNotified&&Clock::now()<deadline;)
					if(!PumpX11(50))return false;
				if(!xSelectionNotified||xSelectionProperty!=XNone){Error("An unsupported clipboard target must be refused");return false;}
				clipboard.clear();
				logger.Info(TC("PASS: X11 clipboard ownership, TARGETS, TIMESTAMP, UTF-8 transfer and refusal"));
				return true;
			}
			float ReadX11Scale()
			{
				// X11 has no fractional-scale protocol; Xft.dpi is what desktops set.
				const char* resources=XResourceManagerString(xDisplay);
				for(const char* line=resources;line&&*line;)
				{
					const char* end=std::strchr(line,'\n');
					if(!std::strncmp(line,"Xft.dpi:",8))
					{
						double dpi=std::atof(line+8);
						return dpi>=48&&dpi<=768?float(std::clamp(dpi/96.0,1.0,4.0)):1.f;
					}
					if(!end)break;
					line=end+1;
				}
				return 1;
			}
			bool InitializeX11()
			{
				XSetErrorHandler(ReportX11Error);
				xDisplay=XOpenDisplay(nullptr);
				if(!xDisplay){Error("Cannot connect to the X server. Check DISPLAY, or run in a Wayland session.");return false;}
				eglDisplay=eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(xDisplay));
				EGLint major,minor;
				if(eglDisplay==EGL_NO_DISPLAY||!eglInitialize(eglDisplay,&major,&minor)||!eglBindAPI(EGL_OPENGL_API))
				{Error("EGL/OpenGL initialization failed; check the Linux Mesa/vendor graphics installation");return false;}
				EGLint attributes[]={EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,0,EGL_NONE};
				EGLConfig config;EGLint count;
				if(!eglChooseConfig(eglDisplay,attributes,&config,1,&count)||!count){Error("No EGL window configuration for OpenGL");return false;}
				// The window has to use the configuration's own visual, or creating
				// the EGL window surface fails with a bad-match error.
				EGLint nativeVisual=0;
				if(!eglGetConfigAttrib(eglDisplay,config,EGL_NATIVE_VISUAL_ID,&nativeVisual)||!nativeVisual)
				{Error("The EGL configuration does not name an X visual");return false;}
				XVisualInfo request{};request.visualid=XVisualID(unsigned(nativeVisual));
				int visualCount=0;
				xVisual=XGetVisualInfo(xDisplay,XVisualIDMask,&request,&visualCount);
				if(!xVisual||!visualCount){Error("No X visual matches the EGL configuration");return false;}
				scale=ReadX11Scale();
				XWindow root=XRootWindow(xDisplay,xVisual->screen);
				xColormap=XCreateColormap(xDisplay,root,xVisual->visual,XAllocNone);
				XSetWindowAttributes windowAttributes{};
				windowAttributes.background_pixel=0;
				windowAttributes.border_pixel=0;
				windowAttributes.colormap=xColormap;
				windowAttributes.event_mask=XKeyPressMask|XButtonPressMask|XButtonReleaseMask|XLeaveWindowMask|
					XPointerMotionMask|XExposureMask|XStructureNotifyMask|XFocusChangeMask|XPropertyChangeMask;
				xWindow=XCreateWindow(xDisplay,root,0,0,unsigned(ToPhysical(width)),unsigned(ToPhysical(height)),0,
					xVisual->depth,XInputOutput,xVisual->visual,XCWBackPixel|XCWBorderPixel|XCWColormap|XCWEventMask,&windowAttributes);
				if(!xWindow){Error("Cannot create the X11 window");return false;}
				const struct { const char* name; XAtom* target; } atoms[]={
					{"WM_PROTOCOLS",&xaWmProtocols},{"WM_DELETE_WINDOW",&xaDeleteWindow},{"_NET_WM_NAME",&xaNetWmName},
					{"_NET_WM_STATE",&xaNetWmState},{"_NET_WM_STATE_MAXIMIZED_VERT",&xaMaxVert},
					{"_NET_WM_STATE_MAXIMIZED_HORZ",&xaMaxHorz},{"_NET_WM_MOVERESIZE",&xaMoveResize},
					{"_MOTIF_WM_HINTS",&xaMotifHints},{"UTF8_STRING",&xaUtf8},{"CLIPBOARD",&xaClipboard},
					{"TARGETS",&xaTargets},{"TEXT",&xaText},{"text/plain",&xaTextPlain},
					{"text/plain;charset=utf-8",&xaTextPlainUtf8},{"TIMESTAMP",&xaTimestamp},
					{"UBA_SELECTION_TEST",&xaSelectionTest},{"_NET_WM_ICON",&xaNetWmIcon}};
				for(auto& entry:atoms)*entry.target=XInternAtom(xDisplay,entry.name,0);
				XAtom protocols[]={xaDeleteWindow};
				XSetWMProtocols(xDisplay,xWindow,protocols,1);
				// The visualizer draws its own title bar, so ask the window manager
				// not to add a second one. Unsupporting managers simply keep theirs.
				const long motifHints[5]={2/*MWM_HINTS_DECORATIONS*/,0,0/*no decorations*/,0,0};
				XChangeProperty(xDisplay,xWindow,xaMotifHints,xaMotifHints,32,XPropModeReplace,
					reinterpret_cast<const unsigned char*>(motifHints),5);
				char resourceName[]="ubavisualizer",resourceClass[]="UbaVisualizer";
				XClassHint classHint{resourceName,resourceClass};
				XSetClassHint(xDisplay,xWindow,&classHint);
				SetX11Icon();
				XSizeHints sizeHints{};
				sizeHints.flags=XPMinSize;
				sizeHints.min_width=ToPhysical(320);sizeHints.min_height=ToPhysical(200);
				XSetWMNormalHints(xDisplay,xWindow,&sizeHints);
				SetX11Cursor(0);
				SetX11Title();
				XMapWindow(xDisplay,xWindow);
				// Mirror the xdg_surface configure handshake: do not render until the
				// server has actually mapped the window and told us its real size.
				for(auto deadline=Clock::now()+2000;!configured&&running&&Clock::now()<deadline;)
					if(!PumpX11(100))return false;
				if(!running)return false;
				if(!configured){Error("The X server did not map the visualizer window");return false;}
				EGLint contextAttributes[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
				eglContext=eglCreateContext(eglDisplay,config,EGL_NO_CONTEXT,contextAttributes);
				if(eglContext==EGL_NO_CONTEXT){Error("OpenGL 3.3 core context creation failed");return false;}
				eglSurface=eglCreateWindowSurface(eglDisplay,config,EGLNativeWindowType(xWindow),nullptr);
				if(eglSurface==EGL_NO_SURFACE||!eglMakeCurrent(eglDisplay,eglSurface,eglSurface,eglContext)){Error("Cannot make EGL window current");return false;}
				eglSwapInterval(eglDisplay,1);
				return true;
			}
			bool InitializeWayland()
			{
				display=wl_display_connect(nullptr);
				if(!display){Error("Cannot connect to Wayland. Run in a Wayland desktop or WSLg; check WAYLAND_DISPLAY and XDG_RUNTIME_DIR.");return false;}
				xkbContext=xkb_context_new(XKB_CONTEXT_NO_FLAGS);
				if(!xkbContext){Error("Cannot initialize xkbcommon");return false;}
				registry=wl_display_get_registry(display);
				static const wl_registry_listener registryListener={
					[](void* data,wl_registry* r,u32 name,const char* interface,u32 version)
					{
						auto& h=*static_cast<LinuxHost*>(data);
						if(!std::strcmp(interface,"wl_compositor")) h.compositor=static_cast<wl_compositor*>(wl_registry_bind(r,name,&wl_compositor_interface,std::min(version,4u)));
						else if(!std::strcmp(interface,"wl_shm")) h.shm=static_cast<wl_shm*>(wl_registry_bind(r,name,&wl_shm_interface,1));
						else if(!std::strcmp(interface,"xdg_wm_base")) h.shell=static_cast<xdg_wm_base*>(wl_registry_bind(r,name,&xdg_wm_base_interface,1));
						else if(!std::strcmp(interface,"wp_viewporter")) h.viewporter=static_cast<wp_viewporter*>(wl_registry_bind(r,name,&wp_viewporter_interface,1));
						else if(!std::strcmp(interface,"wp_fractional_scale_manager_v1")) h.scaleManager=static_cast<wp_fractional_scale_manager_v1*>(wl_registry_bind(r,name,&wp_fractional_scale_manager_v1_interface,1));
						else if(!std::strcmp(interface,"wl_data_device_manager") && version>=3) h.dataManager=static_cast<wl_data_device_manager*>(wl_registry_bind(r,name,&wl_data_device_manager_interface,3));
						else if(!std::strcmp(interface,"wl_seat") && !h.seat && version>=5)
						{
							h.seat=static_cast<wl_seat*>(wl_registry_bind(r,name,&wl_seat_interface,5));
							static const wl_seat_listener seatListener={
								[](void* d,wl_seat*,u32 caps){static_cast<LinuxHost*>(d)->SetupSeat(caps);},
								[](void*,wl_seat*,const char*){}};
							wl_seat_add_listener(h.seat,&seatListener,&h);
						}
					},[](void*,wl_registry*,u32){}};
				wl_registry_add_listener(registry,&registryListener,this);
				if(wl_display_roundtrip(display)<0 || !compositor || !shell){Error("Wayland compositor does not provide wl_compositor and xdg-shell");return false;}
				static const xdg_wm_base_listener shellListener={[](void*,xdg_wm_base* s,u32 serial){xdg_wm_base_pong(s,serial);}};
				xdg_wm_base_add_listener(shell,&shellListener,this);
				surface=wl_compositor_create_surface(compositor);
				if(shm){cursorSurface=wl_compositor_create_surface(compositor);cursorTheme=wl_cursor_theme_load(nullptr,24,shm);}
				if(dataManager && seat)
				{
					dataDevice=wl_data_device_manager_get_data_device(dataManager,seat);
					// Clipboard export only for now; do not advertise paste or URI drops.
					static const wl_data_device_listener listener={
						[](void*,wl_data_device*,wl_data_offer* offer){wl_data_offer_destroy(offer);},
						[](void*,wl_data_device*,u32,wl_surface*,wl_fixed_t,wl_fixed_t,wl_data_offer*){},
						[](void*,wl_data_device*){},[](void*,wl_data_device*,u32,wl_fixed_t,wl_fixed_t){},
						[](void*,wl_data_device*){},[](void*,wl_data_device*,wl_data_offer*){}};
					wl_data_device_add_listener(dataDevice,&listener,this);
				}
				if(viewporter) viewport=wp_viewporter_get_viewport(viewporter,surface);
				if(scaleManager && viewport)
				{
					fractionalScale=wp_fractional_scale_manager_v1_get_fractional_scale(scaleManager,surface);
					static const wp_fractional_scale_v1_listener listener={[](void* d,wp_fractional_scale_v1*,u32 value){auto& h=*static_cast<LinuxHost*>(d);h.scale=std::max(1.f/120,float(value)/120);h.Resize();}};
					wp_fractional_scale_v1_add_listener(fractionalScale,&listener,this);
				}
				shellSurface=xdg_wm_base_get_xdg_surface(shell,surface);
				static const xdg_surface_listener surfaceListener={[](void* d,xdg_surface* s,u32 serial){auto& h=*static_cast<LinuxHost*>(d);xdg_surface_ack_configure(s,serial);h.configured=true;h.Resize();}};
				xdg_surface_add_listener(shellSurface,&surfaceListener,this);
				toplevel=xdg_surface_get_toplevel(shellSurface);
				static const xdg_toplevel_listener topListener={
					[](void* d,xdg_toplevel*,int32_t w,int32_t h,wl_array* states)
					{
						auto& host=*static_cast<LinuxHost*>(d);
						bool wasMaximized=host.maximized;
						host.maximized=false;
						if(states&&states->data)
							for(size_t i=0;i<states->size/sizeof(u32);++i)
							{
								u32 state=static_cast<const u32*>(states->data)[i];
								if(state==1||state==2)host.maximized=true; // xdg_toplevel: maximized/fullscreen
							}
						if(w>0)host.width=w;if(h>0)host.height=h;
						if(!host.maximized){host.normalWidth=host.width;host.normalHeight=host.height;}
						if(host.maximized!=wasMaximized)host.QueueSettingsSave();
					},
					[](void* d,xdg_toplevel*){static_cast<LinuxHost*>(d)->running=false;}};
				xdg_toplevel_add_listener(toplevel,&topListener,this);
				xdg_toplevel_set_title(toplevel,title.c_str());
				xdg_toplevel_set_app_id(toplevel,"com.epicgames.UbaVisualizer");
				xdg_toplevel_set_min_size(toplevel,320,200);
				wl_surface_commit(surface);
				while(!configured && running) if(wl_display_dispatch(display)<0){Error("Wayland disconnected during configure");return false;}
				if(!running)return false;
				eglDisplay=eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(display));
				EGLint major,minor;
				if(eglDisplay==EGL_NO_DISPLAY || !eglInitialize(eglDisplay,&major,&minor) || !eglBindAPI(EGL_OPENGL_API))
				{Error("EGL/OpenGL initialization failed; check the Linux Mesa/WSLg graphics installation");return false;}
				EGLint attributes[]={EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,0,EGL_NONE};
				EGLConfig config;EGLint count;
				if(!eglChooseConfig(eglDisplay,attributes,&config,1,&count)||!count){Error("No EGL window configuration for OpenGL");return false;}
				EGLint contextAttributes[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
				eglContext=eglCreateContext(eglDisplay,config,EGL_NO_CONTEXT,contextAttributes);
				eglWindow=wl_egl_window_create(surface,width,height);
				if(eglContext==EGL_NO_CONTEXT || !eglWindow){Error("OpenGL 3.3 core context creation failed");return false;}
				eglSurface=eglCreateWindowSurface(eglDisplay,config,reinterpret_cast<EGLNativeWindowType>(eglWindow),nullptr);
				if(eglSurface==EGL_NO_SURFACE || !eglMakeCurrent(eglDisplay,eglSurface,eglSurface,eglContext)){Error("Cannot make EGL window current");return false;}
				eglSwapInterval(eglDisplay,1);
				return true;
			}
			bool Initialize()
			{
				std::string configPath=SettingsPath();
				if(configPath.empty())return false;
				VisualizerConfig settings(configPath.c_str());
				bool hasSettings=access(configPath.c_str(),F_OK)==0;
				if(hasSettings&&!settings.Load(logger)){Error("Cannot load visualizer settings; leaving the existing profile unchanged");return false;}
				if(!hasSettings&&errno!=ENOENT){Error("Cannot access visualizer settings; check the profile path and permissions");return false;}
				width=normalWidth=int(std::clamp(settings.width,320u,16384u));
				height=normalHeight=int(std::clamp(settings.height,200u,16384u));
				// The window system is chosen before anything is loaded, so only the
				// libraries that host actually needs are required to be installed.
				displayServer=ResolveVisualizerLinuxDisplay(options.display);
				useX11=displayServer==VisualizerLinuxDisplay::X11;
				std::string runtimeError;
				if(!libraries.Load(runtimeError,displayServer)){Error(runtimeError.c_str());return false;}
				if(!(useX11?InitializeX11():InitializeWayland()))return false;
				if(settings.maximized)RequestMaximized();
				logger.Info(TC("Linux window system: %s; renderer: %s; OpenGL %s"),VisualizerLinuxDisplayName(displayServer),
					reinterpret_cast<const char*>(glGetString(GL_RENDERER)),reinterpret_cast<const char*>(glGetString(GL_VERSION)));
				backend=std::make_unique<VisualizerBackendGL>();
				if(!backend->Initialize(options.font.c_str(),scale)){Error(backend->GetError());return false;}
				view=std::make_unique<LinuxView>(settings,logger,*backend,*this);
				view->InitBrushes();view->UpdateDefaultFont();view->UpdateProcessFont();view->UpdateFont(view->m_popupFont,view->m_defaultFont.height,false);
				backend->SetTopInset(TitleHeight);Resize();
				view->m_panelAnimationsAllowed=true;
				if(!options.file.empty()){if(!view->OpenFile(options.file.c_str(),options.replay))return false;}
				else if(!options.named.empty())
				{
					if(options.named.size()>=view->m_newTraceName.capacity){Error("Named trace is too long");return false;}
					view->m_usingNamed=true;view->m_newTraceName.Append(options.named.c_str());
					if(!view->NewTrace(0,false))return false;
				}
				else if(options.listen)
				{
					if(options.channel.size()>=view->m_listenChannel.capacity){Error("Channel name is too long");return false;}
					channel=std::make_unique<TraceChannel>(logger);
					if(!channel->Init(options.channel.c_str())||!channel->StartListening()){Error("Cannot listen on trace channel");return false;}
					logger.Info(TC("Listening on trace channel file %s"),channel->GetChannelFile().c_str());
					view->m_listenChannel.Append(options.channel.c_str());
					view->m_autoScroll=false;
					StringBuffer<> listeningTitle;
					view->PostNewTitle(view->GetTitlePrefix(listeningTitle).Appendf(TC("Listening for live traces on channel '%s'"), options.channel.c_str()));
				}
				dirty=true;
				if(!hasSettings)QueueSettingsSave();
				return true;
			}
			bool Screenshot(const char* path = nullptr)
			{
				int w=int(std::round(float(width)*scale)),h=int(std::round(float(height)*scale));
				std::vector<u8> pixels(size_t(w)*h*3);
				glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
				FILE* file=std::fopen(path?path:options.screenshot.c_str(),"wb");if(!file)return false;
				bool ok=std::fprintf(file,"P6\n%d %d\n255\n",w,h)>0;
				for(int y=h-1;y>=0 && ok;--y)ok=std::fwrite(pixels.data()+size_t(y)*w*3,3,size_t(w),file)==size_t(w);
				return std::fclose(file)==0 && ok;
			}
			void RenderView()
			{
				// Match ruler text after UI zoom, without per-hover font allocation.
				if(view->m_popupFont.height!=view->m_defaultFont.height)
					view->UpdateFont(view->m_popupFont,view->m_defaultFont.height,false);
				backend->Paint([&](VisualizerBackend::PaintContext& c,RECT rect)
				{
					c.SetFont(view->m_defaultFont);view->PaintAll(c,rect);
					view->PaintVerticalScrollbar(c);
					auto* titleContext=backend->CreateContext(width,height);
					titleContext->FillRect({0,0,width,TitleHeight},backend->CreateSolidBrush(RGB(36,42,50)));
					titleContext->SetFont(view->m_defaultFont);titleContext->SetTextColor(RGB(230,232,236));
					RECT titleClip{8,0,width-72,TitleHeight};
					titleContext->TextInBar(8,{0,0,width,TitleHeight},StringView(title.c_str(),u32(title.size())),&titleClip);
					titleContext->SetPen(backend->CreatePen(RGB(230,232,236)));
					titleContext->Line(width-22,9,width-12,19);titleContext->Line(width-12,9,width-22,19);
					titleContext->SetBrush(nullptr);titleContext->Rectangle(width-53,9,width-43,19);
					backend->DeleteContext(titleContext);
				});
			}
			void Paint()
			{
				// Clear before painting: anything the paint itself asks to redraw
				// (incremental card layout, a menu closing, cached labels) must
				// survive into the next iteration instead of waiting for input.
				dirty=false;
				RenderView();
				++frames;
				if(options.smokeFrames && frames>=options.smokeFrames && !options.screenshot.empty())
					if(!Screenshot())Error("Cannot write screenshot");
				if(glGetError()!=GL_NO_ERROR)Error("OpenGL rendering error");
				if(!useX11)
				{
					// Wayland throttles by frame callback; X11 relies on the swap interval.
					frameCallback=wl_surface_frame(surface);
					static const wl_callback_listener listener={[](void* d,wl_callback* cb,u32){auto& h=*static_cast<LinuxHost*>(d);wl_callback_destroy(cb);h.frameCallback=nullptr;}};
					wl_callback_add_listener(frameCallback,&listener,this);
				}
				if(!eglSwapBuffers(eglDisplay,eglSurface))Error("eglSwapBuffers failed");
				// Some EGL drivers acquire the new-size buffer on swap. Ensure a
				// second frame after resizing, even for an otherwise idle trace. A
				// card still laying out in slices continues the same way Windows
				// re-invalidates from WM_PAINT.
				if(resizeFrame||view->m_tooltipLayoutPending)dirty=true;
				resizeFrame=false;
				if(options.smokeFrames && frames>=options.smokeFrames)running=false;
			}
			bool RunInteractionTests()
			{
				if(view->m_traceView.sessions.empty())return true;
				auto saved=view->m_config;
				float savedX=view->m_scrollPosX,savedY=view->m_scrollPosY;
				auto restore=MakeGuard([&]()
				{
					view->m_selectionPinned=false;view->ClearTooltipInteraction();view->CloseContextMenu();view->Unselect();
					view->m_config=saved;view->UpdateDefaultFont();view->UpdateProcessFont();view->DirtyBitmaps(true);
					view->m_scrollPosX=savedX;view->m_scrollPosY=savedY;
					view->m_processReport.rows.clear();
					view->m_zoomFeedbackText.clear();view->m_zoomFeedbackUntil=0;view->EndScrollZoomGesture();
					leftDragPending=dragging=lastClickValid=false;control=shift=false;
					wheel[0]={};wheel[1]={};wheelSource=WL_POINTER_AXIS_SOURCE_WHEEL;
				});
				auto require=[&](bool ok,const char* reason){if(!ok)Error(reason);return ok;};
				auto move=[&](POINT p){Motion(wl_fixed_from_int(p.x),wl_fixed_from_int(p.y+TitleHeight));};
				auto click=[&](u32 time)
				{
					PointerButton(serial,time,0x110,WL_POINTER_BUTTON_STATE_PRESSED);
					PointerButton(serial,time+10,0x110,WL_POINTER_BUTTON_STATE_RELEASED);
				};
				auto capture=[&](const char* suffix)
				{
					if(options.screenshot.empty())return true;
					std::string path=options.screenshot.substr(0,options.screenshot.find_last_of('.'))+suffix+".ppm";
					return require(Screenshot(path.c_str()),"Interaction regression screenshot failed");
				};
				view->m_selectionPinned=false;view->ClearTooltipInteraction();view->Unselect();
				view->m_config.ActiveWorkView=false;view->m_config.boxHeight=14;view->m_config.tooltipFontSize=13;
				view->UpdateProcessFont();view->UpdateTooltipFonts();view->m_scrollPosY=0;
				RenderView();
				auto findProcess=[&](POINT& result)
				{
					auto* c=backend->CreateContext(view->m_clientWidth,view->m_clientHeight);
					auto cleanup=MakeGuard([&](){backend->DeleteContext(c);});
					for(int y=view->GetSummaryHeight()+1;y<view->GetTimelineTop()-10;++y)
						for(int x=view->m_progressRectLeft+8;x<width-40;x+=32)
						{
							Visualizer::HitTestResult hit;view->HitTest(hit,*c,{x,y});
							if(hit.processSelected && hit.section==2){result={x,y};return true;}
						}
					return false;
				};
				POINT process;
				if(!require(findProcess(process),"Interaction regression requires a visible process fixture"))return false;
				move(process);click(1000);RenderView();
				if(!require(!view->m_selectionPinned,"Single click must not pin process details"))return false;
				click(1150);RenderView();
				if(!require(view->m_selectionPinned&&view->m_processSelected,"Double click must pin process details"))return false;
				RECT details=view->m_tooltipDetailsRect;
				if(!require(details.right>details.left,"Pinned process must expose the Details control"))return false;
				bool expanded=view->m_config.ProcessTooltipDetailsExpanded;
				move({(details.left+details.right)/2,(details.top+details.bottom)/2});click(2000);RenderView();
				if(!require(view->m_selectionPinned&&view->m_config.ProcessTooltipDetailsExpanded!=expanded,
					"Pinned card must not swallow Details clicks"))return false;
				if(!capture("-details"))return false;
				control=true;
				u32 tooltipSize=view->m_config.tooltipFontSize;
				WheelDistance(WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_int(-10));WheelDiscrete(WL_POINTER_AXIS_VERTICAL_SCROLL,-1);WheelFrame();
				if(!require(view->m_config.tooltipFontSize==tooltipSize+1,"Ctrl-wheel must zoom pinned text by one detent"))return false;
				control=false;view->Key(XKB_KEY_Escape,"",false,false);RenderView();
				if(!require(findProcess(process),"Process fixture missing after dismissing details"))return false;
				move(process);view->EndScrollZoomGesture();control=true;
				u32 boxHeight=view->m_config.boxHeight;
				WheelDistance(WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_int(-10));WheelDiscrete(WL_POINTER_AXIS_VERTICAL_SCROLL,-1);
				wheel[WL_POINTER_AXIS_VERTICAL_SCROLL].stopped=true;WheelFrame();
				if(!require(view->m_config.boxHeight==boxHeight+1,"Ctrl-wheel axis/discrete/frame must count one zoom step, not zero or two"))return false;
				wheelSource=WL_POINTER_AXIS_SOURCE_FINGER;
				boxHeight=view->m_config.boxHeight;
				WheelDistance(WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_int(-5));WheelFrame();
				if(!require(view->m_config.boxHeight==boxHeight,"Partial touchpad zoom must accumulate"))return false;
				WheelDistance(WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_int(-5));WheelFrame();
				if(!require(view->m_config.boxHeight==boxHeight+1,"Accumulated touchpad zoom must reach one step"))return false;
				control=false;wheelSource=WL_POINTER_AXIS_SOURCE_WHEEL;view->EndScrollZoomGesture();RenderView();
				if(!require(findProcess(process),"Process fixture missing for drag test"))return false;
				move(process);PointerButton(serial,3000,0x110,WL_POINTER_BUTTON_STATE_PRESSED);
				move({process.x+12,process.y});
				PointerButton(serial,3020,0x110,WL_POINTER_BUTTON_STATE_RELEASED);
				click(3100);
				if(!require(!view->m_selectionPinned,"A drag must cancel the double-click candidate"))return false;
				view->m_scrollPosX=savedX;view->m_scrollPosY=0;lastClickValid=false;RenderView();
				move({20,view->GetSummaryHeight()/2});control=true;view->EndScrollZoomGesture();
				u32 uiSize=view->m_config.fontSize;
				WheelDistance(WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_int(-10));WheelDiscrete(WL_POINTER_AXIS_VERTICAL_SCROLL,-1);WheelFrame();
				control=false;view->EndScrollZoomGesture();RenderView();
				if(!require(view->m_config.fontSize==uiSize+1&&view->m_popupFont.height==view->m_defaultFont.height,
					"Ctrl-wheel UI zoom must also update the timeline readout font"))return false;
				auto pixel=[&](POINT p)
				{
					u8 rgb[3]={};EGLint physicalHeight=0;eglQuerySurface(eglDisplay,eglSurface,EGL_HEIGHT,&physicalHeight);
					glPixelStorei(GL_PACK_ALIGNMENT,1);
					glReadPixels(int(float(p.x)*scale),physicalHeight-1-int(float(p.y+TitleHeight)*scale),1,1,GL_RGB,GL_UNSIGNED_BYTE,rgb);
					return RGB(rgb[0],rgb[1],rgb[2]);
				};
				// A Horde status line, as UBT writes it, links only its painted value.
				if(view->m_config.showStatus)
				{
					const u64 key=(10ull<<32)|6;
					auto& statusMap=view->m_traceView.statusMap;
					bool hadStatus=statusMap.count(key)!=0;
					auto savedStatus=statusMap[key];
					auto restoreStatus=MakeGuard([&](){if(hadStatus)statusMap[key]=savedStatus;else statusMap.erase(key);RenderView();});
					statusMap[key].text=TC("Running. 55 agents");statusMap[key].link=TC("https://example.invalid/horde");
					RenderView();
					if(!require(view->m_statusLinks.size()==1,"The Horde status line must record one link target"))return false;
					RECT status=view->m_statusLinks[0].rect;
					COLORREF statusIdle=pixel({status.left+1,status.top+1});
					move({(status.left+status.right)/2,(status.top+status.bottom)/2});RenderView();
					if(!require(view->m_hyperLinkSelected==statusMap[key].link,"Hovering the Horde value must select its link"))return false;
					if(!require(HoverCursorIndex()==HandCursorIndex,"Status link hover must show the hand cursor"))return false;
					if(!require(pixel({status.left+1,status.top+1})!=statusIdle,"Status link hover must be highlighted"))return false;
					if(!capture("-status-link"))return false;
					move({status.right+40,(status.top+status.bottom)/2});RenderView();
					if(!require(view->m_hyperLinkSelected.empty(),"The link must end with its painted text"))return false;
					statusMap[key].link=TC("file:///etc/passwd");RenderView();
					move({(status.left+status.right)/2,(status.top+status.bottom)/2});RenderView();
					if(!require(!view->m_hyperLinkSelected.empty()&&!view->OpenSelectedHyperLink(),"Only http(s) links may be opened"))return false;
				}
				// Reproduce a long helper name next to the external-link button.
				if(view->m_traceView.sessions.size()>1 && view->GetSessionLink(1).count)
				{
					auto name=view->m_traceView.sessions[1].name;
					auto restoreName=MakeGuard([&](){view->m_traceView.sessions[1].name=name;});
					view->m_traceView.sessions[1].name=TC("helper-04-14-129-with-a-very-long-name-next-to-the-link-button");
					RenderView();
					RECT baseInfo=view->GetSessionInfoRect(0);
					int top=-1;
					auto* c=backend->CreateContext(view->m_clientWidth,view->m_clientHeight);
					for(int y=0;y<view->GetTimelineTop();++y)
					{
						Visualizer::HitTestResult hit;view->HitTest(hit,*c,{baseInfo.left+2,y});
						if(hit.sessionInfoSelected && hit.sessionSelectedIndex==1){top=y-baseInfo.top;break;}
					}
					backend->DeleteContext(c);
					if(!require(top>=0,"Linked helper header must be visible"))return false;
					RECT link=view->GetSessionLinkRect(1,top),info=view->GetSessionInfoRect(top);
					move({(info.left+info.right)/2,(info.top+info.bottom)/2});RenderView();
					COLORREF infoHighlight=pixel({info.left+1,info.top+1});
					COLORREF linkIdle=pixel({link.left+1,link.top+1});
					move({(link.left+link.right)/2,(link.top+link.bottom)/2});RenderView();
					if(!require(view->m_sessionSelectedIndex==1&&!view->m_hyperLinkSelected.empty()&&!view->m_sessionInfoSelected,
						"Link hover must select the link, not Info or collapse"))return false;
					if(!require(HoverCursorIndex()==HandCursorIndex,"Link hover must show the hand cursor"))return false;
					if(!require(pixel({link.left+1,link.top+1})==infoHighlight && infoHighlight!=linkIdle,
						"Link and Info must use the same hover highlight"))return false;
					if(!capture("-link"))return false;
				}
				move({width/2,view->GetTimelineTop()+2});RenderView();
				if(!require(view->m_popupFont.height==view->m_defaultFont.height,"Timeline readout font must match ruler/UI text"))return false;
				auto popupHandle=view->m_popupFont.handle;
				RenderView();
				if(!require(popupHandle==view->m_popupFont.handle,"Hover must reuse the readout font"))return false;
				if(!capture("-timeline"))return false;
				if(!require(view->m_timelineSelected!=0,"Timeline hover must select a real readout"))return false;
				view->OpenMenu(VisualizerMenuKind::Options,{width-280,view->GetSummaryHeight()});RenderView();
				bool shortcut=false;
				for(auto& row:view->m_contextMenuRows)
					for(u32 i=0;i<row.text.size();++i)if(row.text[i]=='\t')shortcut=true;
				if(!require(shortcut,"Menu regression must include a tab-separated keyboard shortcut"))return false;
				if(!capture("-menu"))return false;
				view->CloseContextMenu(false);
				{
					// The client-drawn vertical scrollbar must appear for tall content,
					// take the pointer over the right edge, page on track clicks, follow
					// thumb drags, leave the right corners to the resize frame, and hide
					// again when the content fits.
					view->m_scrollPosY=0;view->m_selectionPinned=false;RenderView();
					while(view->m_contentHeight<=view->m_clientHeight&&view->m_config.boxHeight<200)
					{view->m_config.boxHeight+=20;view->UpdateProcessFont();view->DirtyBitmaps(true);RenderView();}
					if(!require(view->m_contentHeight>view->m_clientHeight,"Scrollbar regression needs content taller than the window"))return false;
					RECT track=view->m_vScrollTrack,thumb=view->m_vScrollThumb;
					if(!require(view->HasVerticalScrollbar()&&thumb.top==track.top&&track.right==view->m_clientWidth-LinuxView::ScrollbarEdgeGap&&
						track.top==view->ScrollRegionTop()&&track.top>0&&track.bottom==view->GetTimelineTop()&&track.bottom<view->m_clientHeight&&
						thumb.bottom<track.bottom,"Tall content must show a scrollbar over the scrolling region with the thumb at the top"))return false;
					int travel=track.bottom-track.top-(thumb.bottom-thumb.top);
					int overflow=view->m_contentHeight-view->m_clientHeight;
					POINT thumbCenter{(track.left+track.right)/2,(thumb.top+thumb.bottom)/2};
					move(thumbCenter);
					if(!require(HoverCursorIndex()==0,"The scrollbar must show the arrow, not the right resize cursor"))return false;
					PointerButton(serial,5000,0x110,WL_POINTER_BUTTON_STATE_PRESSED);
					if(!require(view->m_vScrollDragging,"Pressing the thumb must start a scrollbar drag"))return false;
					move({thumbCenter.x,thumbCenter.y+travel/2});
					PointerButton(serial,5050,0x110,WL_POINTER_BUTTON_STATE_RELEASED);
					RenderView();
					float expected=-float(std::lround(double(travel/2)*double(overflow)/double(travel)));
					if(!require(!view->m_vScrollDragging&&std::abs(view->m_scrollPosY-expected)<=1.f&&std::abs(view->m_vScrollThumb.top-track.top-travel/2)<=1,
						"Dragging the thumb halfway must scroll halfway"))return false;
					float paged=view->m_scrollPosY;
					move({thumbCenter.x,(track.top+view->m_vScrollThumb.top)/2});click(5100);RenderView();
					if(!require(view->m_scrollPosY==std::min(0.f,paged+float(view->m_clientHeight)),"Clicking the track above the thumb must page up"))return false;
					move({view->m_clientWidth-2,thumbCenter.y});
					if(!require(HoverCursorIndex()==5,"The strip outside the scrollbar must still resize the right edge"))return false;
					move({view->m_clientWidth-2,view->m_clientHeight-2});
					if(!require(HoverCursorIndex()==8,"The bottom-right corner must stay a resize handle beside the scrollbar"))return false;
					int realHeight=view->m_contentHeight;
					view->m_contentHeight=view->m_clientHeight;view->UpdateVerticalScrollbar();
					bool hidden=!view->HasVerticalScrollbar();
					view->m_contentHeight=realHeight;view->UpdateVerticalScrollbar();
					if(!require(hidden,"Content that fits must not show a scrollbar"))return false;
					if(!capture("-scrollbar"))return false;
				}
				logger.Info(TC("PASS: native double-click, drag cancellation, pinned Details, Ctrl-wheel, touchpad, link hover, timeline font and vertical scrollbar"));
				return true;
			}
			bool RunSettingsTest()
			{
				auto require=[&](bool ok,const char* reason){if(!ok)Error(reason);return ok;};
				auto clickMenu=[&](u32 command)
				{
					view->OpenMenu(VisualizerMenuKind::Options,{30,40});
					RenderView();
					for(auto& row:view->m_contextMenuRows)
						if(row.command==command&&row.enabled)
						{
							POINT p{(row.rect.left+row.rect.right)/2,(row.rect.top+row.rect.bottom)/2};
							return view->HandleContextMenuClick(p);
						}
					return false;
				};
				auto& c=view->m_config;
				const auto& phase=options.settingsTest;
				if(phase=="write")
				{
					if(!require(!c.ScaleHorizontalWithScrollWheel&&c.AutoSaveSettings,"Settings write test requires a fresh profile"))return false;
					if(!require(clickMenu(Popup_ScaleHorizontalWithScrollWheel)&&c.ScaleHorizontalWithScrollWheel,
						"Wheel zoom menu item must toggle its actual setting"))return false;
					view->OpenMenu(VisualizerMenuKind::Options,{30,40});
					bool checked=false;
					for(auto& row:view->m_contextMenuRows)
						if(row.command==Popup_ScaleHorizontalWithScrollWheel)checked=row.checked;
					view->CloseContextMenu(false);
					if(!require(checked,"Wheel zoom checkbox must remain checked when reopening Options"))return false;
					POINT anchor{width/2,view->GetSummaryHeight()+50};
					Motion(wl_fixed_from_int(anchor.x),wl_fixed_from_int(anchor.y+TitleHeight));
					control=shift=false;view->EndScrollZoomGesture();
					float oldScale=c.horizontalScaleValue,oldY=view->m_scrollPosY;
					WheelDistance(WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_int(-10));
					WheelDiscrete(WL_POINTER_AXIS_VERTICAL_SCROLL,-1);WheelFrame();
					if(!require(c.horizontalScaleValue>oldScale&&view->m_scrollPosY==oldY,
						"Enabled wheel setting must zoom horizontally without modifier keys"))return false;
					if(!require(clickMenu(Popup_DarkMode)&&!c.DarkMode,"Theme setting must be actionable"))return false;
					c.fontSize=16;c.tooltipFontSize=15;c.menuFontSize=14;c.boxHeight=10;c.graphHeight=80;
					c.ProcessTooltipDetailsExpanded=true;
					view->UpdateDefaultFont();view->UpdateProcessFont();view->DirtyBitmaps(true);
					width=normalWidth=1180;height=normalHeight=760;maximized=false;Resize();
					view->MarkSettingsDirty();
					view->m_zoomFeedbackText.clear();view->m_zoomFeedbackUntil=0;
					logger.Info(TC("Settings regression: waiting for the normal idle-save timer"));
					return true;
				}
				if(phase=="disable")
				{
					if(!require(c.AutoSaveSettings&&c.ScaleHorizontalWithScrollWheel&&!c.DarkMode,"Disable test must load the previous saved profile"))return false;
					if(!require(clickMenu(Popup_AutoSaveSettings)&&!c.AutoSaveSettings,"Remember setting must toggle off"))return false;
					if(!require(clickMenu(Popup_ScaleHorizontalWithScrollWheel)&&!c.ScaleHorizontalWithScrollWheel&&
						clickMenu(Popup_DarkMode)&&c.DarkMode,"Unsaved edits must still affect the current window"))return false;
					return true;
				}
				if(phase=="manual")
				{
					if(!require(!c.AutoSaveSettings&&c.ScaleHorizontalWithScrollWheel&&!c.DarkMode,"Disabled autosave must not have stored subsequent edits"))return false;
					if(!require(clickMenu(Popup_ScaleHorizontalWithScrollWheel)&&clickMenu(Popup_DarkMode)&&
						clickMenu(Popup_SaveSettings)&&settingsSaveCount!=0,"Save settings now must work with autosave disabled"))return false;
					return true;
				}
				if(phase=="close")
				{
					if(!require(!c.AutoSaveSettings&&!c.ScaleHorizontalWithScrollWheel&&c.DarkMode,
						"Close test must load the manually saved profile"))return false;
					if(!require(clickMenu(Popup_AutoSaveSettings)&&c.AutoSaveSettings&&
						clickMenu(Popup_ScaleHorizontalWithScrollWheel)&&c.ScaleHorizontalWithScrollWheel&&
						clickMenu(Popup_Quit)&&!running,"Quit must flush pending preference edits before the debounce timer"))return false;
					return true;
				}
				bool manual=phase=="read-manual";
				bool closed=phase=="read-close";
				bool expectedRemember=phase=="read"||closed;
				if(!require(c.AutoSaveSettings==expectedRemember&&c.ScaleHorizontalWithScrollWheel==!manual&&c.DarkMode==(manual||closed),
					"Preferences were not restored correctly in the fresh process"))return false;
				if(!require(c.fontSize==16&&c.tooltipFontSize==15&&c.menuFontSize==14&&c.boxHeight==10&&c.graphHeight==80&&c.ProcessTooltipDetailsExpanded,
					"Font, graph, process and detail preferences were not restored"))return false;
				if(!require(c.width==1180&&c.height==760&&width==1180&&height==760,
					"Saved window size must be applied before creating the native window"))return false;
				Motion(wl_fixed_from_int(width/2),wl_fixed_from_int(view->GetSummaryHeight()+50+TitleHeight));
				control=shift=false;view->EndScrollZoomGesture();
				float restoredScale=c.horizontalScaleValue;
				WheelDistance(WL_POINTER_AXIS_VERTICAL_SCROLL,wl_fixed_from_int(-10));
				WheelDiscrete(WL_POINTER_AXIS_VERTICAL_SCROLL,-1);WheelFrame();
				if(!require(c.ScaleHorizontalWithScrollWheel?c.horizontalScaleValue>restoredScale:c.horizontalScaleValue==restoredScale,
					"Restored wheel preference must control real unmodified wheel behavior"))return false;
				logger.Info(TC("PASS: fresh-process settings restore (%s)"),phase.c_str());
				return true;
			}
			int Run()
			{
				if(!Initialize())return 1;
				if(options.liveTest) liveTest = std::make_unique<LinuxLiveTraceTest>(options.channel.c_str());
				if(!options.settingsTest.empty()&&!RunSettingsTest())return 1;
				if(options.selfTest)
				{
					if(!backend->RunRegressionTests()){Error(backend->GetError());return 1;}
					float oldScale=scale;
					if(viewport||useX11)
					{
						scale=1.5f;Resize();
						if(!backend->RunRegressionTests()){Error(backend->GetError());return 1;}
						scale=oldScale;Resize();
						// On X11 both sizes were only requested. Let the window manager
						// deliver both configures now, so the pixel checks below read a
						// window whose framebuffer matches its logical size again.
						if(useX11)
						{
							int expectedWidth=ToPhysical(width),expectedHeight=ToPhysical(height);
							for(auto deadline=Clock::now()+2000;Clock::now()<deadline&&(xPhysicalWidth!=expectedWidth||xPhysicalHeight!=expectedHeight);)
								if(!PumpX11(50))return 1;
							if(xPhysicalWidth!=expectedWidth||xPhysicalHeight!=expectedHeight){Error("Regression: X11 window did not return to its size after the scale test");return 1;}
						}
					}
					view->m_filterString.clear();
					view->Key(XKB_KEY_e,"\xc3\xa9",false,false);
					if(view->m_filterString.size()!=2){Error("Regression: UTF-8 filter input");return 1;}
					view->Key(XKB_KEY_BackSpace,"",false,false);
					if(!view->m_filterString.empty()){Error("Regression: UTF-8 backspace");return 1;}
					view->ShowHelp();view->Key(XKB_KEY_Escape,"",false,false);
					if(view->m_helpVisible){Error("Regression: help dismissal");return 1;}
					{
						// The resize frame must cover all four edges and corners, beat the
						// title bar at the top corners, stay out of the interior and the
						// rest of the title bar, and disappear while maximized.
						constexpr u32 T=XDG_TOPLEVEL_RESIZE_EDGE_TOP,B=XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
						constexpr u32 L=XDG_TOPLEVEL_RESIZE_EDGE_LEFT,R=XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
						auto edge=[&](int x,int y){return ResizeEdgeAt(float(x),float(y));};
						bool ok=edge(0,0)==(T|L)&&edge(width-1,0)==(T|R)&&edge(0,height-1)==(B|L)&&edge(width-1,height-1)==(B|R)
							&&edge(ResizeCorner-1,ResizeBorder-1)==(T|L)&&edge(ResizeBorder-1,ResizeCorner-1)==(T|L)
							&&edge(width/2,0)==T&&edge(width/2,height-1)==B&&edge(0,height/2)==L&&edge(width-1,height/2)==R
							&&edge(ResizeCorner,ResizeBorder)==0&&edge(width/2,ResizeBorder)==0&&edge(width/2,TitleHeight-1)==0
							&&edge(width/2,height/2)==0&&edge(width-40,TitleHeight/2)==0
							&&ResizeCursorIndex(T|L)==1&&ResizeCursorIndex(R)==5&&ResizeCursorIndex(B|R)==8&&ResizeCursorIndex(0)==0
							&&CursorShapes[ResizeCursorIndex(T|R)].direction==XMoveResizeSizeTopRight;
						bool wasMaximized=maximized;maximized=true;ok=ok&&edge(0,0)==0&&edge(width-1,height-1)==0;maximized=wasMaximized;
						if(!ok){Error("Regression: window resize frame hit test");return 1;}
					}
					{
						// A paint that leaves card layout pending must schedule the next
						// frame itself, and a redraw requested during a paint must not
						// be wiped by the paint's own bookkeeping.
						unsigned savedFrames=frames;
						view->m_tooltipLayoutPending=true;Paint();bool pendingRearms=dirty;
						view->m_tooltipLayoutPending=false;Paint();bool idleClears=!dirty;
						frames=savedFrames;dirty=true;
						if(!pendingRearms||!idleClears){Error("Regression: paint must re-arm only while card layout is pending");return 1;}
					}
					{
						// A listed trace this build cannot read must be explained and must
						// not be the one auto-switching keeps trying.
						Visualizer::TraceTab tab;tab.name=tab.label=TC("incompatible-regression");tab.key=TC("named:incompatible-regression");tab.live=true;tab.incompatibleVersion=TraceVersion+1;
						view->m_traceTabs.push_back(tab);view->m_pendingAutoTraceKey=tab.key;
						StringBuffer<> text;bool explained=view->GetIncompatibleTraceText(text)&&text.Contains(TC("Rebuild UbaVisualizer"));
						// The loaded fixture is a retained file trace, which rightly holds the
						// view; the switching rule under test is the listener's, with no
						// current trace. The real key and file name are restored afterwards.
						TString savedKey=view->m_currentTraceKey;StringBuffer<> savedFile;savedFile.Append(view->m_fileName);
						bool savedPinned=view->m_selectionPinned,savedHold=view->m_holdTraceForReplay;
						view->m_currentTraceKey.clear();view->m_fileName.Clear();view->m_selectionPinned=false;view->m_holdTraceForReplay=false;view->CloseContextMenu(false);
						{SCOPED_FUTEX(view->m_activeTracesLock,lock);view->m_activeTraces.clear();view->m_activeTraces.push_back(tab.name);}
						view->RefreshTraceTabs(true);
						bool released=view->m_pendingAutoTraceKey.empty()&&view->m_currentTraceKey.empty();
						{SCOPED_FUTEX(view->m_activeTracesLock,lock);view->m_activeTraces.clear();}
						view->m_currentTraceKey=savedKey;view->m_fileName.Clear().Append(savedFile);view->m_selectionPinned=savedPinned;view->m_holdTraceForReplay=savedHold;
						view->RefreshTraceTabs(false);
						for(auto it=view->m_traceTabs.begin();it!=view->m_traceTabs.end();)if(it->key==tab.key)it=view->m_traceTabs.erase(it);else ++it;
						if(!explained){Error("Regression: incompatible live traces must be explained on the empty screen");return 1;}
						if(!released){Error("Regression: an incompatible live trace must not stay pending and block auto-switching");return 1;}
					}
					if(useX11&&!TestX11Icon())return 1;
					if(useX11&&!TestX11Clipboard())return 1;
					if(!RunInteractionTests())return 1;
					logger.Info(TC("Linux regressions passed: nested clips, cached-label translation, UTF-8, font metrics, DPI, help and resize frame"));
				}
				auto nextUpdate=Clock::now();
				while(running)
				{
					if(useX11){if(!PumpX11(0))break;}
					else if(wl_display_dispatch_pending(display)<0){Error("Wayland disconnected");break;}
					FlushClipboard();
					auto now=Clock::now();
					if(settingsSaveAt&&now>=settingsSaveAt)
					{
						bool saved=SaveSettings(false);
						if(options.settingsTest=="write")
						{
							if(!saved){Error("Settings regression: automatic save failed");break;}
							if(settingsSaveCount){logger.Info(TC("PASS: idle automatic settings save"));running=false;}
						}
					}
					if(now>=nextUpdate)
					{
						if(channel)
						{
							Vector<TString> names;
							if(channel->ReadAll(names))
							{
								// The Linux host and trace discovery run on this one UI thread.
								view->m_activeTraces=std::move(names);
								dirty=view->RefreshTraceTabs(true)||dirty;
							}
						}
						if(!view->m_traceView.finished && (!view->m_fileName.IsEmpty()||view->m_usingNamed))
							dirty=view->UpdateTrace()||dirty;
						if(liveTest)
						{
							if(!liveTest->Tick(*view,logger,liveTestFinished)){Error("Live trace regression failed");break;}
							dirty=true;
						}
						nextUpdate=now+100;
					}
					if(repeatKey && now>=nextRepeat)
					{Key(repeatKey-1);nextRepeat=now+std::max(1,1000/std::max(1,repeatRate));}
					dirty=view->AdvancePanelAnimation(GetTime())||dirty;
					dirty=view->AdvanceZoomFeedback(GetTime())||dirty;
					if((dirty||options.smokeFrames) && !frameCallback)
					{
						Paint();
						if(liveTestFinished) running=false;
					}
					if(!running)break;
					int flush=0;
					if(!useX11)
					{
						// Pair prepare/read/cancel even on poll errors. A static completed
						// trace blocks until input, rather than running an idle paint loop.
						while(wl_display_prepare_read(display)!=0)
							if(wl_display_dispatch_pending(display)<0){Error("Wayland dispatch failed");break;}
						if(!running)break;
						flush=wl_display_flush(display);
						if(flush<0 && errno!=EAGAIN){wl_display_cancel_read(display);Error("Wayland flush failed");break;}
					}
					int wait=-1;
					now=Clock::now();
					if(channel || (!view->m_paused && !view->m_traceView.finished && (view->m_usingNamed||!view->m_fileName.IsEmpty())))
						wait=std::max(0,int(nextUpdate-now));
					if(view->WantsPanelMotion()||view->WantsZoomFeedback())wait=wait<0?16:std::min(wait,16);
					if(repeatKey){int r=std::max(0,int(nextRepeat-now));wait=wait<0?r:std::min(wait,r);}
					if(settingsSaveAt){int s=std::max(0,int(settingsSaveAt-now));wait=wait<0?s:std::min(wait,s);}
					// A frame already requested, or a smoke run counting frames, must
					// not sit in the event wait until the pointer happens to move.
					// Wayland waits for its frame callback instead of spinning.
					if((dirty||options.smokeFrames)&&!frameCallback)wait=0;
					// X11 needs no writable-side bookkeeping: Xlib owns its own buffer
					// and the clipboard is served from SelectionRequest, not a pipe.
					if(useX11){if(!PumpX11(wait))break;continue;}
					std::vector<pollfd> fds{{wl_display_get_fd(display),short(POLLIN|(flush<0?POLLOUT:0)),0}};
					for (auto& write : clipboardWrites) fds.push_back({write.fd,POLLOUT,0});
					int ready=poll(fds.data(),fds.size(),wait);
					auto fd=fds[0];
					if(ready>0 && (fd.revents&POLLIN))
					{if(wl_display_read_events(display)<0){Error("Wayland read failed");break;}}
					else wl_display_cancel_read(display);
					if((ready<0 && errno!=EINTR)||(ready>0&&(fd.revents&(POLLERR|POLLHUP|POLLNVAL)))){Error("Wayland connection lost");break;}
				}
				if(view->m_config.AutoSaveSettings&&settingsDirty)
					if(!SaveSettings(false))failed=true;
				logger.Info(TC("Linux visualizer rendered %u frames"),frames);
				return failed?1:0;
			}
		};

		LinuxView::LinuxView(VisualizerConfig& config,Logger& logger,VisualizerBackendGL& backend,LinuxHost& h)
			: Visualizer(config,logger,backend),host(h)
		{
			m_clientWidth=h.width;m_clientHeight=h.height-LinuxHost::TitleHeight;m_startTime=GetTime();
			std::memset(m_activeProcessCountHistory,0,sizeof(m_activeProcessCountHistory));
		}
		void LinuxView::Redraw(bool){host.dirty=true;}
		void LinuxView::UpdateScrollbars(bool redraw)
		{
			m_scrollPosY=std::clamp(m_scrollPosY,-float(std::max(0,m_contentHeight-m_clientHeight)),0.f);
			m_scrollPosX=std::clamp(m_scrollPosX,-float(std::max(0,m_contentWidth-m_clientWidth)),0.f);
			UpdateVerticalScrollbar();
			if(redraw)Redraw(false);
		}
		bool LinuxView::HitVerticalScrollbar(POINT p) const
		{
			return HasVerticalScrollbar()&&p.x>=m_vScrollTrack.left&&p.x<m_vScrollTrack.right&&p.y>=m_vScrollTrack.top&&p.y<m_vScrollTrack.bottom;
		}
		void LinuxView::UpdateVerticalScrollbar()
		{
			// Content height is measured while painting, so this runs both after
			// PaintAll and whenever the scroll position moves between paints.
			int overflow=m_contentHeight-m_clientHeight;
			if(overflow<=0||m_clientHeight<=0||ActiveProcessesShouldFillHeight())
			{
				m_vScrollTrack={};m_vScrollThumb={};m_vScrollDragging=m_vScrollHovered=false;
				return;
			}
			int top=ScrollRegionTop(),bottom=ScrollRegionBottom();
			if(bottom-top<ScrollbarMinThumb){m_vScrollTrack={};m_vScrollThumb={};m_vScrollDragging=m_vScrollHovered=false;return;}
			m_vScrollTrack={m_clientWidth-ScrollbarEdgeGap-ScrollbarWidth,top,m_clientWidth-ScrollbarEdgeGap,bottom};
			int trackHeight=bottom-top;
			int thumbHeight=std::min(trackHeight,std::max(ScrollbarMinThumb,int((long long)trackHeight*m_clientHeight/m_contentHeight)));
			int travel=trackHeight-thumbHeight;
			int thumbTop=top+(travel?std::clamp(int(std::lround(double(travel)*double(-m_scrollPosY)/double(overflow))),0,travel):0);
			int inset=m_vScrollHovered||m_vScrollDragging?1:2;
			m_vScrollThumb={m_vScrollTrack.left+inset,thumbTop,m_vScrollTrack.right-inset,thumbTop+thumbHeight};
		}
		void LinuxView::PaintVerticalScrollbar(PaintContext& context)
		{
			UpdateVerticalScrollbar();
			if(!HasVerticalScrollbar())return;
			// Same theme brushes as the pinned-card scrollbar; the track is
			// translucent because it overlays the content rather than reserving
			// client width the way the native Windows bar does.
			context.FillRectF(float(m_vScrollTrack.left),float(m_vScrollTrack.top),float(m_vScrollTrack.right),float(m_vScrollTrack.bottom),m_traceButtonBrush,0.7f);
			context.FillRect(m_vScrollThumb,m_vScrollHovered||m_vScrollDragging?m_tracePinBrush:m_traceButtonSelectedBrush);
		}
		bool LinuxView::PressVerticalScrollbar(POINT p)
		{
			if(!HitVerticalScrollbar(p))return false;
			if(p.y>=m_vScrollThumb.top&&p.y<m_vScrollThumb.bottom)
			{
				m_vScrollDragging=true;m_vScrollDragOffset=p.y-m_vScrollThumb.top;
			}
			else
			{
				// Page towards the click, like the native bar's track.
				m_scrollPosY+=p.y<m_vScrollThumb.top?float(m_clientHeight):-float(m_clientHeight);
				UpdateScrollbars(false);UpdateSelection();
			}
			Redraw(false);
			return true;
		}
		void LinuxView::DragVerticalScrollbar(POINT p)
		{
			if(!m_vScrollDragging||!HasVerticalScrollbar())return;
			int thumbHeight=m_vScrollThumb.bottom-m_vScrollThumb.top;
			int travel=m_vScrollTrack.bottom-m_vScrollTrack.top-thumbHeight;
			int overflow=m_contentHeight-m_clientHeight;
			int thumbTop=std::clamp(p.y-m_vScrollDragOffset,m_vScrollTrack.top,m_vScrollTrack.top+std::max(0,travel));
			float y=travel>0?-float(std::lround(double(thumbTop-m_vScrollTrack.top)*double(overflow)/double(travel))):0.f;
			if(y==m_scrollPosY)return;
			m_scrollPosY=y;
			UpdateScrollbars(true);
		}
		void LinuxView::ReleaseVerticalScrollbar()
		{
			if(!m_vScrollDragging)return;
			m_vScrollDragging=false;
			UpdateVerticalScrollbar();Redraw(false);
		}
		void LinuxView::PostNewTitle(const StringView& title){host.SetTitle(title);}
		bool LinuxView::HasFocus()const{return host.focused;}
		bool LinuxView::UpdateSelection(){return m_mouseOverWindow && Visualizer::UpdateSelection(host.point);}
		void LinuxView::SchedulePanelAnimation(bool){host.dirty=true;}
		void LinuxView::CopyTextToClipboard(const TString& text){host.SetClipboard(text);}
		void LinuxView::MarkSettingsDirty(){host.QueueSettingsSave();}
		bool LinuxView::OpenHyperLink(const TString& url)
		{
			// xdg-open can wait on the browser, so a shell backgrounds it and
			// exits at once; the URL is passed as $1, never parsed by the shell.
			const char* argv[]={"/bin/sh","-c","xdg-open \"$1\" >/dev/null 2>&1 &","sh",url.c_str(),nullptr};
			pid_t pid=0;
			if(posix_spawn(&pid,"/bin/sh",nullptr,nullptr,const_cast<char* const*>(argv),environ)!=0)
			{m_logger.Warning(TC("Failed to start xdg-open for %s"),url.c_str());return false;}
			int status=0;
			while(waitpid(pid,&status,0)<0&&errno==EINTR){}
			return true;
		}
		void LinuxView::PaintEmptyScreen(PaintContext& c)
		{
			StringBuffer<> lines[3];
			lines[0].Append(m_listenChannel.count?TC("Listening for Linux UBA traces"):TC("No trace loaded"));
			lines[1].Append(TC("Open a trace with -file=/path/build.uba"));
			u32 rows=GetIncompatibleTraceText(lines[2])?3u:2u;
			c.SetFont(m_popupFont);DrawCenteredText(c,lines,rows,nullptr);
		}
		void LinuxView::ExecutePlatformMenuCommand(u32 command)
		{
			if(command>=Popup_TraceFirst && command-Popup_TraceFirst<m_traceMenuKeys.size())
			{ActivateTraceTab(m_traceMenuKeys[command-Popup_TraceFirst]);Redraw(false);return;}
			bool fonts=false;
			switch(command)
			{
			case Popup_Quit: host.running=false;return;
			case Popup_SaveSettings: host.SaveSettings(true,true);return;
			case Popup_AutoSaveSettings:
				m_config.AutoSaveSettings=!m_config.AutoSaveSettings;
				MarkSettingsDirty();
				// Persist the checkbox itself, including turning remembering off.
				// Subsequent changes are then left unsaved unless explicitly saved.
				host.SaveSettings(true,true);Redraw(false);return;
			case Popup_Replay: NewTrace(1,false);return;
			case Popup_Play: SetPlaybackPaused(false);Redraw(false);return;
			case Popup_Pause: SetPlaybackPaused(true);Redraw(false);return;
			case Popup_JumpToEnd: NewTrace(0,false);return;
			case Popup_PinTrace: ToggleTracePin(m_currentTraceKey);return;
			case Popup_PinDetails:
				m_selectionPinned=true;m_tooltipAnchor=host.point;m_tooltipScroll=0;Redraw(false);return;
			case Popup_CopySessionInfo: CopyTextToClipboard(GetSelectedSessionInfo());return;
			case Popup_CopyProcessInfo: CopyTextToClipboard(GetSelectedProcessInfo());return;
			case Popup_CopyProcessLog: CopyTextToClipboard(GetSelectedProcessLog());return;
			case Popup_CopyProcessBreadcrumbs: CopyTextToClipboard(GetSelectedProcessBreadcrumbs());return;
			case Popup_CopyWorkInfo: CopyTextToClipboard(GetSelectedWorkInfo());return;
			case Popup_Help: ShowHelp();return;
			case Popup_ExpandAll: SetAllSessionsCollapsed(false);return;
			case Popup_CollapseAll: SetAllSessionsCollapsed(true);return;
			case Popup_ToggleSession: ToggleSession(m_sessionSelectedIndex);return;
			case Popup_Overview: case Popup_MinimalPanel:
				SetActiveWorkView(command==Popup_MinimalPanel);break;
			case Popup_AnimatePanel:
				m_config.AnimateActiveWork=!m_config.AnimateActiveWork;
				SyncActiveWorkView(GetTime(),false);SchedulePanelAnimation(false);break;
			case Popup_CollapseNewHelpers: SetCollapseNewHelpers(!m_config.CollapseNewHelpers);break;
			case Popup_AutoScaleHorizontal:
				SetAutoScaleHorizontal(!m_config.AutoScaleHorizontal,true);
				if(m_config.AutoScaleHorizontal){m_autoScroll=true;UpdateAutoscroll();}
				break;
			case Popup_CompactView:
				if(IsActiveWorkView()){SetActiveWorkView(false);m_config.CompactView=true;}
				else m_config.CompactView=!m_config.CompactView;
				fonts=true;break;
			case Popup_DarkMode: m_config.DarkMode=!m_config.DarkMode;InitBrushes();fonts=true;break;
			case Popup_IncreaseFontSize: case Popup_DecreaseFontSize:
				m_config.fontSize=u32(std::clamp(int(m_config.fontSize)+(command==Popup_IncreaseFontSize?1:-1),8,30));
				fonts=true;break;
			case Popup_GraphCompact: SetGraphHeight(24);break;
			case Popup_GraphMedium: SetGraphHeight(48);break;
			case Popup_GraphLarge: SetGraphHeight(96);break;
			case Popup_GraphTall: SetGraphHeight(192);break;
			default:
				bool handled=true;
				switch(command)
				{
				#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) case u32(Popup_LayerFirst)+u32(VisualizerFlag_##name): m_config.show##name=!m_config.show##name;break;
				UBA_VISUALIZER_FLAGS1
				#undef UBA_VISUALIZER_FLAG
				#define UBA_VISUALIZER_FLAG(name, defaultValue, desc) case Popup_##name: m_config.name=!m_config.name;break;
				UBA_VISUALIZER_FLAGS2
				#undef UBA_VISUALIZER_FLAG
				default:handled=false;break;
				}
				if(!handled)
				{
					m_tooltipActionStatus=TC("This file/platform action is not available in the Linux preview.");
					m_logger.Warning(TC("%s"),m_tooltipActionStatus.c_str());Redraw(false);return;
				}
				break;
			}
			EndScrollZoomGesture();
			if(fonts){UpdateDefaultFont();UpdateProcessFont();}
			DirtyBitmaps(true);RecalculateLayout();MarkSettingsDirty();Redraw(false);
		}
		bool LinuxView::OpenFile(const char* path,u32 replay)
		{
			if(std::strlen(path)>=m_fileName.capacity){host.Error("Trace path is too long");return false;}
			m_fileName.Clear().Append(path);m_usingNamed=false;
			if(!NewTrace(replay,false)){host.Error("Cannot open trace file");return false;}
			return true;
		}
		bool LinuxView::Click(POINT p, bool doubleClick)
		{
			if(m_contextMenuOpen){HandleContextMenuClick(p);return true;}
			// Specific controls and text selection precede the pinned-card
			// catch-all, which consumes every remaining click inside the card.
			if(HandleTooltipDetailsClick(p)||BeginTooltipSelection(p,host.shift)||HandlePinnedTooltipClick(p))return true;
			if(m_selectionPinned){m_selectionPinned=false;ClearTooltipInteraction();Unselect();}
			Visualizer::UpdateSelection(p);
			if(HandleTraceControl())return true;
			if(m_buttonSelected==Button_Help){ShowHelp();return true;}
			if(m_buttonSelected==Button_Layers){OpenMenu(VisualizerMenuKind::View,p);return true;}
			if(m_buttonSelected==Button_Options){OpenMenu(VisualizerMenuKind::Options,p);return true;}
			if(p.x>=m_filterCompactRect.left&&p.x<m_filterCompactRect.right&&p.y>=m_filterCompactRect.top&&p.y<m_filterCompactRect.bottom)
			{ToggleFilterCompactView();return true;}
			if(m_sessionCollapseSelected){ToggleSession(m_sessionSelectedIndex);return true;}
			if(!m_hyperLinkSelected.empty()){OpenSelectedHyperLink();return true;}
			if(m_timelineSelected!=0){Seek(MsToTime(u64(std::max(0.f,m_timelineSelected)*1000)));return true;}
			if(doubleClick && (m_processSelected||m_workSelected||m_sessionInfoSelected||m_errorsSelected||m_statsSelected||m_activeProcessGraphSelected))
			{m_selectionPinned=true;m_tooltipAnchor=p;m_tooltipScroll=0;Redraw(false);return true;}
			Redraw(false);
			return false;
		}
		void LinuxView::Key(xkb_keysym_t key,const char* text,bool control,bool shift)
		{
			if(key==XKB_KEY_Escape)
			{
				if(m_contextMenuOpen)CloseContextMenu();
				else if(m_selectionPinned||m_helpVisible||m_buildStatsVisible){m_selectionPinned=false;m_helpVisible=false;m_buildStatsVisible=false;ClearTooltipInteraction();Unselect();}
				else if(!m_filterString.empty()){m_filterString.clear();FilterChanged();}
			}
			else if(key==XKB_KEY_F1)ShowHelp();
			else if(control&&(key==XKB_KEY_c||key==XKB_KEY_C))
			{
				// Match the Windows host: an empty selection leaves the clipboard alone.
				auto selected=GetTooltipCopyText(false);
				if(!selected.empty())CopyTextToClipboard(selected);
			}
			else if(control&&(key==XKB_KEY_a||key==XKB_KEY_A))SelectAllTooltipText();
			else if(control&&key==XKB_KEY_Tab){SetActiveWorkView(!IsActiveWorkView());MarkSettingsDirty();}
			else if(control&&(key==XKB_KEY_l||key==XKB_KEY_L))OpenMenu(VisualizerMenuKind::View,{20,20});
			else if(key==XKB_KEY_space&&m_filterString.empty())SetPlaybackPaused(!m_paused);
			else if(key==XKB_KEY_BackSpace&&!m_filterString.empty())
			{
				size_t pos=m_filterString.size()-1;
				while(pos && (u8(m_filterString[pos])&0xc0)==0x80)--pos;
				m_filterString.resize(pos);FilterChanged();
			}
			else if(key==XKB_KEY_Up||key==XKB_KEY_Down)HandleScroll(host.point,0,key==XKB_KEY_Up?40.f:-40.f,control,shift);
			else if(key==XKB_KEY_Page_Up||key==XKB_KEY_Page_Down)HandleScroll(host.point,0,key==XKB_KEY_Page_Up?float(m_clientHeight)*.8f:-float(m_clientHeight)*.8f,false,false);
			else if(!control&&*text&&u8(*text)>=32&&m_filterString.size()+std::strlen(text)<=4096){m_filterString+=text;FilterChanged();}
			Redraw(false);
		}
	}
	int RunVisualizerLinux(const VisualizerLinuxOptions& options)
	{
		std::signal(SIGPIPE,SIG_IGN); // A clipboard reader may close its pipe early.
		LinuxHost host(options);
		return host.Run();
	}
}
