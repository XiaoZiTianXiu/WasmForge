// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaVisualizerWin.h"
#include "UbaConfig.h"
#include "UbaVisualizerBackendD2D.h"
#include "UbaVisualizerHost.h"
#include "UbaVisualizerMenu.h"

#include <algorithm>
#include <cstdlib>
#include <uxtheme.h>
#include <dwmapi.h>
#include <imm.h>
#include <shellscalingapi.h>
#include <shlobj_core.h>

#pragma comment (lib, "Shcore.lib")
#pragma comment (lib, "UxTheme.lib")
#pragma comment (lib, "Dwmapi.lib")
#pragma comment (lib, "Imm32.lib")
#define WM_NEWTRACE WM_USER+1
#define WM_SETTITLE WM_USER+2
#define WM_TRACESCHANGED WM_USER+3
#define WM_SHOWMENU WM_USER+4
#define WM_EXECUTEMENU WM_USER+5

namespace uba
{
	// Returns true if any window in the parent chain belongs to a Java AWT host
	static bool IsAWTHost(HWND hwnd)
	{
		wchar_t className[256];
		HWND cur = hwnd;
		HWND desktop = GetDesktopWindow();
		while (cur && cur != desktop)
		{
			if (GetClassNameW(cur, className, sizeof(className) / sizeof(wchar_t)) > 0 &&
				wcsncmp(className, L"SunAwt", 6) == 0)
				return true;

			HWND next = GetWindow(cur, GW_OWNER);
			if (!next)
				next = GetAncestor(cur, GA_PARENT);
			cur = next;
		}
		return false;
	}

#if PLATFORM_WINDOWS
	extern bool g_isInAssertMessageBox;
#endif

	bool VisualizerWin::OpenHyperLink(const TString& url)
	{
		return INT_PTR(ShellExecuteW(m_hwnd, L"open", url.c_str(), NULL, NULL, SW_SHOW)) > 32;
	}

	bool VisualizerWin::OpenSourceFile(const SourceLocation& source)
	{
		if (!IsSourceFilePath(source.path)) return false;
		if (OpenSourceInParent(m_hwnd, m_parentHwnd, source)) return true;
		// File associations receive only a validated existing path, no command line.
		// Relative source paths are tried in the working directory and trace directory.
		auto open = [&](const TString& candidate) {
			wchar_t full[32768];
			DWORD length = GetFullPathNameW(candidate.c_str(), DWORD(sizeof_array(full)), full, nullptr);
			if (!length || length >= sizeof_array(full) || !IsSourceFilePath(StringView(full, length))) return false;
			DWORD attributes = GetFileAttributesW(full);
			if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
			SHELLEXECUTEINFOW info{sizeof(info)};
			info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC; info.hwnd = m_hwnd;
			info.lpFile = full; info.nShow = SW_SHOWNORMAL;
			return ShellExecuteExW(&info) != FALSE;
		};
		if (open(source.path)) return true;
		if (source.path[0] == '/' || source.path[0] == '\\' || (source.path.size() > 1 && source.path[1] == ':')) return false;
		u32 end = m_fileName.count;
		while (end && m_fileName.data[end - 1] != '/' && m_fileName.data[end - 1] != '\\') --end;
		if (!end) return false;
		TString candidate(m_fileName.data, end); candidate += source.path;
		return open(candidate);
	}

	void VisualizerWin::ShowLayersMenu()
	{
		auto r = GetSummaryButtonRect(Button_Layers);
		OpenMenu(VisualizerMenuKind::View, {r.left, r.bottom});
	}

	void VisualizerWin::ExecutePlatformMenuCommand(u32 command) { SendMessage(m_hwnd, WM_EXECUTEMENU, command, 0); }

	bool VisualizerWin::HasFocus() const
	{
		HWND focused = GetFocus();
		return m_hwnd && GetForegroundWindow() == GetAncestor(m_hwnd, GA_ROOT) && (focused == m_hwnd || IsChild(m_hwnd, focused));
	}

	VisualizerBackend& CreateBackend(VisualizerConfig& config, VisualizerWin& v)
	{
		if (!config.useGDI)
		{
			auto d2d = new VisualizerBackendD2D(v);
			if (d2d->Create())
				return *d2d;
			delete d2d;
		}
		return *new VisualizerBackendGDI(v);
	}

	VisualizerWin::VisualizerWin(VisualizerConfig& config, Logger& logger)
	:	Visualizer(config, logger, CreateBackend(config, *this))
	{
		memset(m_activeProcessFont, 0, sizeof(m_activeProcessFont));
		memset(m_activeProcessCountHistory, 0, sizeof(m_activeProcessCountHistory));
		BOOL animations = TRUE;
		SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
		m_panelAnimationsAllowed = animations && TCV("D2D").Equals(m_backend.GetName());
	}

	void VisualizerWin::GetFontMetrics(int& outFh, int& outOffset, int height)
	{
		if (TStrcmp(m_backend.GetName(), TC("D2D")) == 0)
		{
			// D2D fits actual font metrics to this line box, without the old GDI offsets.
			outFh = height;
			outOffset = 0;
		}
		else
			Visualizer::GetFontMetrics(outFh, outOffset, height);
	}

	VisualizerWin::~VisualizerWin()
	{
		m_looping = false;

		// Make sure GetMessage is triggered out of its slumber
		PostMessage(m_hwnd, WM_QUIT, 0, 0);

		m_thread.Wait();
		delete m_client;
	}

	bool VisualizerWin::ShowUsingListener(const wchar_t* channelName)
	{
		TraceChannel channel(m_logger);
		if (!channel.Init(channelName))
		{
			m_logger.Error(L"TODO");
			return false;
		}

		channel.StartListening();

		m_listenTimeout.Create(EventResetType_Auto);

		m_listenChannel.Append(channelName);
		m_looping = true;
		m_autoScroll = false;
		if (!StartHwndThread())
			return true;

		{
			StringBuffer<> title;
			PostNewTitle(GetTitlePrefix(title).Appendf(L"Listening for new sessions on channel '%s'", m_listenChannel.data));
		}

		while (m_hwnd)
		{
			if (m_locked)
			{
				m_listenTimeout.IsSet(1000);
				continue;
			}

			if (m_parentHwnd && !IsWindow(m_parentHwnd))
				PostQuit();

			Vector<TString> traces;
			if (!channel.ReadAll(traces))
			{
				m_logger.Error(L"TODO2");
				return false;
			}

			{
				SCOPED_FUTEX(m_activeTracesLock, lock);
				m_activeTraces = std::move(traces);
			}
			// Selection, pin lifetime and layout belong to the window thread.
			PostMessage(m_hwnd, WM_TRACESCHANGED, 0, 0);

			m_listenTimeout.IsSet(1000);
		}

		return true;
	}

	bool VisualizerWin::ShowUsingNamedTrace(const wchar_t* namedTrace)
	{
		m_looping = true;
		if (!StartHwndThread())
			return true;
		m_newTraceName.Append(namedTrace);
		m_usingNamed = true;
		PostNewTrace(0, false);
		return true;
	}

	bool VisualizerWin::ShowUsingSocket(NetworkBackend& backend, const wchar_t* host, u16 port)
	{
		NetworkClient* activeClient = nullptr;
		NetworkClient* oldClient = nullptr;

		auto destroyClient = MakeGuard([&]() { m_client = nullptr; delete activeClient; });
		m_looping = true;
		m_autoScroll = false;
		if (!StartHwndThread())
			return true;

		m_clientDisconnect.Create(EventResetType_Manual);

		wchar_t dots[] = TC("....");
		u32 dotsCounter = 0;

		StringBuffer<256> traceName;
		while (m_hwnd)
		{
			if (!activeClient)
			{
				bool ctorSuccess = true;
				NetworkClientCreateInfo ncci;
				ncci.workerCount = 0;
				activeClient = new NetworkClient(ctorSuccess, ncci);
				if (!ctorSuccess)
					return false;
			}

			StringBuffer<> title;
			PostNewTitle(GetTitlePrefix(title).Appendf(L"Trying to connect to %s:%u%s", host, port, dots + ((dotsCounter--) % 4)));

			bool timedOut;
			if (!activeClient->Connect(backend, host, port, &timedOut))
				continue;
			m_client = activeClient;

			PostNewTitle(GetTitlePrefix(title).Appendf(L"Connected to %s:%u", host, port));
			PostNewTrace(0, false);

			if (oldClient)
			{
				delete oldClient;
				oldClient = nullptr;
			}

			while (m_hwnd && !m_clientDisconnect.IsSet(100) && activeClient->IsConnected())
			{
				m_trace.UpdateReceiveClient(*activeClient);
			}

			activeClient->Disconnect();

			while (activeClient->IsConnected())
			{
				Sleep(500);
				if (!activeClient->SendKeepAlive())
					break;
			}
			PostNewTitle(GetTitlePrefix(title).Appendf(L"Disconnected..."));

			oldClient = activeClient;
			activeClient = nullptr;

			m_clientDisconnect.Reset();
		}
		return true;
	}

	bool VisualizerWin::ShowUsingFile(const wchar_t* fileName, u32 replay)
	{
		m_looping = true;
		m_autoScroll = false;
		m_fileName.Append(fileName);
		if (!StartHwndThread())
			return true;
		PostNewTrace(replay, 0);
		return true;
	}

	bool VisualizerWin::StartHwndThread()
	{
		m_thread.Start([this]() { ThreadLoop(); return 0;}, TC("UbaHwnd"));
		while (!m_hwnd)
			if (m_thread.Wait(10))
				return false;
		return true;
	}

	bool VisualizerWin::HasWindow()
	{
		return m_looping == true;
	}

	HWND VisualizerWin::GetHwnd()
	{
		return m_hwnd;
	}

	void VisualizerWin::Lock(bool lock)
	{
		m_locked = lock;
	}

	void VisualizerWin::ThreadLoop()
	{
		HWND parentHwnd = (HWND)(uintptr_t)m_config.parent;
		bool isAWTHost = parentHwnd && IsAWTHost(parentHwnd);
		DPI_AWARENESS_CONTEXT previousDpiContext = nullptr;
		if (parentHwnd && !isAWTHost)
		{
			// Cross-process WS_CHILD windows must match the host's awareness before creation.
			// Keep this context for the UI thread so layout and host sizing use the same units.
			DPI_AWARENESS_CONTEXT hostDpiContext = GetWindowDpiAwarenessContext(parentHwnd);
			if (!hostDpiContext || !(previousDpiContext = SetThreadDpiAwarenessContext(hostDpiContext)))
			{
				m_looping = false;
				m_logger.Error(L"Failed to adopt DPI awareness of parentHwnd 0x%llx", m_config.parent);
				return;
			}
		}
		auto restoreDpiContext = MakeGuard([&]() { if (previousDpiContext) SetThreadDpiAwarenessContext(previousDpiContext); });

		HINSTANCE hInstance = GetModuleHandle(NULL);
		int winPosX = m_config.x;
		int winPosY = m_config.y;

		UINT monitorDpiX = USER_DEFAULT_SCREEN_DPI, monitorDpiY = USER_DEFAULT_SCREEN_DPI;
		if (!m_config.placementInPixels)
		{
			// The DPI-unaware build saw the desktop scaled by 96 / system dpi, so its saved position is virtualized
			if (HMONITOR primary = MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY))
				GetDpiForMonitor(primary, MDT_EFFECTIVE_DPI, &monitorDpiX, &monitorDpiY);
			winPosX = MulDiv(winPosX, int(monitorDpiY), USER_DEFAULT_SCREEN_DPI);
			winPosY = MulDiv(winPosY, int(monitorDpiY), USER_DEFAULT_SCREEN_DPI);
		}

		// Saved size is in DIPs so it means the same on every monitor; position is in pixels
		if (HMONITOR monitor = MonitorFromPoint({ winPosX, winPosY }, MONITOR_DEFAULTTOPRIMARY))
			GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &monitorDpiX, &monitorDpiY);
		UpdateDpi(parentHwnd && !isAWTHost ? GetDpiForWindow(parentHwnd) : monitorDpiY);
		int winWidth = int(float(m_config.width) * m_dpiScale);
		int winHeight = int(float(m_config.height) * m_dpiScale);

		RECT rectCombined;
		SetRectEmpty(&rectCombined);
		EnumDisplayMonitors(0, 0, [](HMONITOR hMon,HDC hdc,LPRECT lprcMonitor,LPARAM pData)
			{
				RECT* rectCombined = reinterpret_cast<RECT*>(pData);
				UnionRect(rectCombined, rectCombined, lprcMonitor);
				return TRUE;
			}, (LPARAM)&rectCombined);

		winPosX = Max(int(rectCombined.left), winPosX);
		winPosY = Max(int(rectCombined.top), winPosY);
		winPosX = Min(int(rectCombined.right) - winWidth, winPosX);
		winPosY = Min(int(rectCombined.bottom) - winHeight, winPosY);

		WNDCLASSEX wndClassEx;
		ZeroMemory(&wndClassEx, sizeof(wndClassEx));
		wndClassEx.cbSize = sizeof(wndClassEx);
		wndClassEx.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
		wndClassEx.lpfnWndProc = &StaticWinProc;
		wndClassEx.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(123));
		wndClassEx.hCursor = 0;
		wndClassEx.hInstance = hInstance;
		wndClassEx.hbrBackground = NULL;
		wndClassEx.lpszClassName = TEXT("UbaVisualizer");
		ATOM wndClassAtom = RegisterClassEx(&wndClassEx);
		const TCHAR* windowClassName = MAKEINTATOM(wndClassAtom);

		auto unreg = MakeGuard([&]() { UnregisterClass(windowClassName, hInstance); });

		UpdateDefaultFont();

		UpdateProcessFont();

		//const TCHAR* fontName = TEXT("Consolas");
		//m_popupFont.handle = CreateFontW(-12, 0, 0, 0, FW_NORMAL, false, false, false, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, fontName);

		m_popupFont.handle = m_backend.CreateFont(TEXT("Consolas"), 16, false);
		m_popupFont.height = 14;
		//m_popupFont = (FontHandle)GetStockObject(SYSTEM_FIXED_FONT);

		DWORD scrollbarFlags = 0;
		m_verticalScrollBarEnabled = !ActiveProcessesShouldFillHeight();
		if (m_verticalScrollBarEnabled)
			scrollbarFlags |= WS_VSCROLL;
		m_horizontalScrollBarEnabled = !m_config.AutoScaleHorizontal;
		if (m_horizontalScrollBarEnabled)
			scrollbarFlags |= WS_HSCROLL;

		DWORD windowStyle = WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_CLIPCHILDREN | scrollbarFlags;

		DWORD exStyle = 0;
		if (m_config.parent)
			windowStyle = WS_POPUP | scrollbarFlags;

		StringBuffer<> title;
		GetTitlePrefix(title).Append(L"Initializing...");

		HWND hwnd = CreateWindowEx(exStyle, windowClassName, title.data, windowStyle, winPosX, winPosY, winWidth, winHeight, NULL, NULL, hInstance, this);
		m_hwnd = hwnd;
		UpdateDpi(GetDpiForWindow(hwnd));
		CaptureWindowedPlacement();

		if (hwnd)
			ImmAssociateContextEx(hwnd, NULL, IACE_CHILDREN);

		auto destroyWin = [&]()
			{
				if (m_hwnd)
				{
					if (m_config.AutoSaveSettings)
						SaveSettings();
					DestroyWindow(m_hwnd);
					m_hwnd = 0;
				}
			};

		BOOL cloak = TRUE;
		DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
		auto exitCloak = MakeGuard([&]() { cloak = FALSE; DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak)); });

		if (m_config.DarkMode)
			UpdateTheme();

		// Initialize OLE for Drag and Drop support.
		if (HRESULT res = ::OleInitialize(NULL); FAILED(res))
			m_logger.Warning(TC("OleInitialize failed (0x%08x). Drag and drop disabled"), res);
		else if (HRESULT res2 = ::RegisterDragDrop(hwnd, this); FAILED(res2))
			m_logger.Warning(TC("RegisterDragDrop failed (0x%08x). Drag and drop disabled"), res2);

		UpdateClientSize();

		m_backend.Init(m_hwnd);

		LOGBRUSH br = { 0 };
		GetObject(m_backgroundBrush, sizeof(br), &br);
		m_processUpdatePen = CreatePen(PS_SOLID, 2, RGB(GetRValue(br.lbColor), GetGValue(br.lbColor), GetBValue(br.lbColor)));

		{
			PaintContext* context = m_backend.CreateContext(m_clientWidth, m_clientHeight);
			HitTestResult res;
			HitTest(res, *context, { -1, -1 });
			m_backend.DeleteContext(context);
		}

		if (m_config.parent)
		{
			exitCloak.Execute();

			m_parentHwnd = parentHwnd;

			if (isAWTHost)
			{
				// AWT host  use OWNED top-level window.
				LONG curExStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
				SetWindowLong(hwnd, GWL_EXSTYLE, curExStyle | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);
				SetWindowLongPtr(hwnd, GWLP_HWNDPARENT, (LONG_PTR)m_parentHwnd);
			}
			else
			{
				// Non-AWT host (UnrealVS / WPF, plain Win32, …): WS_CHILD path.
				// If not child it will not propagate keyboard presses etc to parent.
				SetWindowLong(hwnd, GWL_STYLE, WS_CHILD | scrollbarFlags);
				SetLastError(ERROR_SUCCESS);
				if (!SetParent(hwnd, m_parentHwnd) && GetLastError() != ERROR_SUCCESS)
					m_logger.Error(L"SetParent failed using parentHwnd 0x%llx", m_parentHwnd);
			}

			// Parenting can move the window to a monitor with a different DPI.
			UpdateDpi(GetDpiForWindow(hwnd));
			UpdateClientSize();

			UpdateWindow(m_hwnd);
			UpdateScrollbars(true);
			PostMessage(m_parentHwnd, 0x0444, 0, (LPARAM)hwnd);
		}
		else
		{
			ShowWindow(hwnd, m_config.maximized ? SW_SHOWMAXIMIZED : SW_SHOW);
			UpdateWindow(m_hwnd);
			UpdateScrollbars(true);
			exitCloak.Execute();
		}

		m_startTime = GetTime();

		while (m_looping)
		{
			DWORD timeoutMs = 2000;
			// Wake for input that is already queued as well as new input, so a
			// paint or timer that became pending during the previous drain is
			// never left waiting for the next unrelated message.
			DWORD result = MsgWaitForMultipleObjectsEx(0, NULL, timeoutMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
			if (result == WAIT_TIMEOUT)
			{
				// Nothing arrived, yet part of the window is still invalid: the
				// paint message was never synthesized, so paint it directly.
				if (m_hwnd && GetUpdateRect(m_hwnd, nullptr, FALSE)) UpdateWindow(m_hwnd);
				continue;
			}
			if (result != WAIT_OBJECT_0)
				break;
			MSG msg;
			while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
			{
				TranslateMessage(&msg);
				DispatchMessage(&msg);

				// It may happen that we receive the WM_DESTOY message from within the DistpachMessage above and handle it directly in WndProc.
				// So before trying to call GetMessage again, we just need to validate that m_looping is still true otherwise we could end
				// up waiting forever for this thread to exit.
				if (!m_looping || msg.message == WM_QUIT || msg.message == WM_DESTROY || msg.message == WM_CLOSE)
				{
					destroyWin();
					m_looping = false;
					if (m_listenTimeout.IsCreated())
						m_listenTimeout.Set();
					break;
				}
			}
		}

		destroyWin();
	}

	void VisualizerWin::Pause(bool pause)
	{
		if (m_paused == pause || m_traceView.finished)
			return;
		SetPlaybackPaused(pause);
		if (!pause)
			SetTimer(m_hwnd, 0, 200, NULL);
		Redraw(false);
	}

	void VisualizerWin::StartDragToScroll(const POINT& anchor)
	{
		// Uses reference-counter method since multiple input events (left and middle mouse button) can trigger the drag-to-scroll mechansim
		if (m_dragToScrollCounter == 0)
		{
			m_dragToScrollMoved = false;
			m_mouseAnchor = { anchor.x, anchor.y };
			m_scrollAtAnchorX = m_scrollPosX;
			m_scrollAtAnchorY = m_scrollPosY;
			SetCapture(m_hwnd);
			Redraw(false);
		}
		++m_dragToScrollCounter;
	}

	void VisualizerWin::StopDragToScroll()
	{
		if (m_dragToScrollCounter > 0)
			--m_dragToScrollCounter;
		if (m_dragToScrollCounter != 0)
			return;

		ReleaseCapture();
		m_dragToScrollMoved = false;
		if (UpdateSelection())
			Redraw(false);
	}

	void VisualizerWin::CaptureWindowedPlacement()
	{
		if (!m_hwnd || IsZoomed(m_hwnd) || IsIconic(m_hwnd))
		{
			return;
		}
		RECT rect;
		GetWindowRect(m_hwnd, &rect);
		m_windowedX = rect.left;
		m_windowedY = rect.top;
		m_windowedWidth = u32(float(rect.right - rect.left) / m_dpiScale + 0.5f);
		m_windowedHeight = u32(float(rect.bottom - rect.top) / m_dpiScale + 0.5f);
	}

	void VisualizerWin::SaveSettings()
	{
		if (!m_windowedWidth || !m_windowedHeight)
		{
			CaptureWindowedPlacement();
		}

		if (m_windowedWidth && m_windowedHeight)
		{
			m_config.x = m_windowedX;
			m_config.y = m_windowedY;
			m_config.width = m_windowedWidth;
			m_config.height = m_windowedHeight;
		}
		m_config.placementInPixels = true;
		m_config.maximized = IsZoomed(m_hwnd) != 0;
		SaveConfig();
		m_settingsDirty = false;
	}

	void VisualizerWin::ChangeFontSize(int offset)
	{
		m_config.fontSize += offset;
		m_config.fontSize = Max(m_config.fontSize, 10u);
		m_settingsDirty = true;
		UpdateDefaultFont();
		ShowZoomFeedback(ContextMenuZoomKind::Canvas, 0);
		Redraw(true);
	}

	void VisualizerWin::Redraw(bool now)
	{
		u32 flags = RDW_INVALIDATE;
		if (now)
			flags |= RDW_UPDATENOW;
		RedrawWindow(m_hwnd, NULL, NULL, flags);

		u32 activeProcessCount = u32(m_trace.m_activeProcesses.size());
		for (u32 i=0; i!=sizeof_array(m_activeProcessCountHistory); ++i)
			m_activeProcessCountHistory[i] = activeProcessCount;
	}

	void VisualizerWin::StopUpdate()
	{
		KillTimer(m_hwnd, 0);
	}

	void VisualizerWin::SchedulePanelAnimation(bool animate)
	{
		bool panelMotion = (animate || WantsPanelMotion()) && m_config.AnimateActiveWork && m_panelAnimationsAllowed;
		u32 interval = (WantsZoomFeedback() || panelMotion) && !IsIconic(m_hwnd) ? (panelMotion && m_panelRows.size() <= 256 ? 16u : 33u) : 0u;
		if (interval == m_panelTimerInterval) return;
		m_panelTimerInterval = interval;
		if (interval) SetTimer(m_hwnd, 2, interval, nullptr);
		else KillTimer(m_hwnd, 2);
	}

	void VisualizerWin::PaintEmptyScreen(PaintContext& context)
	{
		if (!m_parentHwnd)
			Visualizer::PaintEmptyScreen(context);
		else
		{
			StringBuffer<> str[3];
			if (m_listenChannel.count)
			{
				str[0].Appendf(TC("Listening for new sessions on channel '%s'"), m_listenChannel.data);
				if (!m_config.ShowAllTraces)
				{
					OwnerInfo ownerInfo = GetOwnerInfo();
					if (ownerInfo.pid)
						str[1].Appendf(TC("Filtering by '_%s%u'"), ownerInfo.id, ownerInfo.pid);
				}
			}
			u32 rows = GetIncompatibleTraceText(str[2]) ? 3u : 2u;
			context.SetFont(m_popupFont);
			Visualizer::DrawCenteredText(context, str, rows, nullptr);
		}
	}

	void VisualizerWin::FinishIncompatible()
	{
		StringBuffer<> title;
		SetWindowTextW(m_hwnd, GetTitlePrefix(title).Appendf(L" (Listening for new sessions on channel '%s')", m_listenChannel.data).data);
	}

	void VisualizerWin::CopyTextToClipboard(const TString& str)
	{
		if (!OpenClipboard(m_hwnd))
			return;
		if (auto hglbCopy = GlobalAlloc(GMEM_MOVEABLE, (str.size() + 1) * sizeof(TCHAR)))
		{
			if (auto lptstrCopy = GlobalLock(hglbCopy))
			{
				memcpy(lptstrCopy, str.data(), (str.size() + 1) * sizeof(TCHAR));
				GlobalUnlock(hglbCopy);
				EmptyClipboard();
				SetClipboardData(CF_UNICODETEXT, hglbCopy);
			}
		}
		CloseClipboard();
	}

	bool VisualizerWin::UpdateSelection()
	{
		if (!m_mouseOverWindow || m_dragToScrollCounter > 0)
			return false;
		POINT pos;
		GetCursorPos(&pos);
		ScreenToClient(m_hwnd, &pos);
		return Visualizer::UpdateSelection(ToDip(pos));
	}

	void VisualizerWin::UpdateScrollbars(bool redraw)
	{
		SCROLLINFO si;
		si.cbSize = sizeof(SCROLLINFO);
		si.fMask = SIF_ALL | SIF_DISABLENOSCROLL;
		si.nMin = 0;
		si.nMax = m_contentHeight;
		si.nPage = int(m_clientHeight);
		si.nPos = -int(m_scrollPosY);
		si.nTrackPos = 0;

		bool updateFrame = false;
		if (ActiveProcessesShouldFillHeight())
		{
			if (m_verticalScrollBarEnabled)
			{
				SetWindowLong(m_hwnd, GWL_STYLE, GetWindowLong(m_hwnd, GWL_STYLE) & ~WS_VSCROLL);
				m_verticalScrollBarEnabled = false;
				updateFrame = true;
			}
		}
		else
		{
			if (!m_verticalScrollBarEnabled)
			{
				SetWindowLong(m_hwnd, GWL_STYLE, GetWindowLong(m_hwnd, GWL_STYLE) | WS_VSCROLL);
				m_verticalScrollBarEnabled = true;
				updateFrame = true;
			}
			SetScrollInfo(m_hwnd, SB_VERT, &si, redraw);
		}

		if (m_config.AutoScaleHorizontal)
		{
			if (m_horizontalScrollBarEnabled)
			{
				SetWindowLong(m_hwnd, GWL_STYLE, GetWindowLong(m_hwnd, GWL_STYLE) & ~WS_HSCROLL);
				m_horizontalScrollBarEnabled = false;
				updateFrame = true;
			}
		}
		else
		{
			if (!m_horizontalScrollBarEnabled)
			{
				SetWindowLong(m_hwnd, GWL_STYLE, GetWindowLong(m_hwnd, GWL_STYLE) | WS_HSCROLL);
				m_horizontalScrollBarEnabled = true;
				updateFrame = true;
			}

			si.nMax = m_contentWidth;
			si.nPage = m_clientWidth;
			si.nPos = -int(m_scrollPosX);
			SetScrollInfo(m_hwnd, SB_HORZ, &si, redraw);
		}

		if (updateFrame)
			SetWindowPos(m_hwnd, NULL, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
	}

	void VisualizerWin::UpdateTheme()
	{
		SetWindowTheme(m_hwnd, m_config.DarkMode ? L"DarkMode_Explorer" : L"Explorer", NULL);
		SendMessageW(m_hwnd, WM_THEMECHANGED, 0, 0);
		BOOL useDarkMode = m_config.DarkMode;
		u32 attribute = 20; // DWMWA_USE_IMMERSIVE_DARK_MODE
		DwmSetWindowAttribute(m_hwnd, attribute, &useDarkMode, sizeof(useDarkMode));
	}

	bool VisualizerWin::UpdateDpi(u32 dpi)
	{
		if (!dpi)
			dpi = USER_DEFAULT_SCREEN_DPI;
		if (dpi == m_dpi)
			return false;
		m_dpi = dpi;
		m_dpiScale = float(dpi) / float(USER_DEFAULT_SCREEN_DPI);
		return true;
	}

	void VisualizerWin::UpdateClientSize()
	{
		RECT r;
		GetClientRect(m_hwnd, &r);
		m_clientPixelWidth = r.right;
		m_clientPixelHeight = r.bottom;
		// Round up so content reaches the last pixel row/column
		m_clientWidth = int(ceilf(float(r.right) / m_dpiScale));
		m_clientHeight = int(ceilf(float(r.bottom) / m_dpiScale));
	}

	POINT VisualizerWin::ToDip(POINT pixels) const
	{
		return { int(float(pixels.x) / m_dpiScale), int(float(pixels.y) / m_dpiScale) };
	}

	POINT VisualizerWin::ToPixels(POINT dips) const
	{
		return { int(float(dips.x) * m_dpiScale), int(float(dips.y) * m_dpiScale) };
	}

	HRESULT VisualizerWin::QueryInterface(REFIID riid, void** ppvObject)
	{
		if (IID_IDropTarget == riid || IID_IUnknown == riid)
		{
			AddRef();
			*ppvObject = (IDropTarget*)(this);
			return S_OK;
		}
		else
		{
			*ppvObject = NULL;
			return E_NOINTERFACE;
		}
	}

	ULONG VisualizerWin::AddRef(void)
	{
		return InterlockedIncrement(&m_OLEReferenceCount);
	}

	ULONG VisualizerWin::Release(void)
	{
		InterlockedDecrement(&m_OLEReferenceCount);
		return m_OLEReferenceCount;
	}

	HRESULT VisualizerWin::DragEnter(__RPC__in_opt IDataObject* pDataObj, ::DWORD grfKeyState, POINTL pt, __RPC__inout ::DWORD* pdwEffect)
	{
		if (pDataObj == nullptr)
			return E_FAIL;
		if (pdwEffect == nullptr)
			return E_POINTER;
		*pdwEffect = DROPEFFECT_COPY;
		return S_OK;
	}

	HRESULT VisualizerWin::DragOver(::DWORD grfKeyState, POINTL pt, __RPC__inout ::DWORD* pdwEffect)
	{
		if (pdwEffect == nullptr)
			return E_POINTER;
		*pdwEffect = DROPEFFECT_COPY;
		return S_OK;
	}

	HRESULT VisualizerWin::DragLeave(void)
	{
		return S_OK;
	}

	HRESULT VisualizerWin::Drop(__RPC__in_opt IDataObject* pDataObj, ::DWORD grfKeyState, POINTL pt, __RPC__inout ::DWORD* pdwEffect)
	{
		if (pDataObj == nullptr)
			return E_FAIL;
		if (pdwEffect == nullptr)
			return E_POINTER;

		// Utility to ensure resource release
		struct FOLEResourceGuard
		{
			STGMEDIUM& StorageMedium;
			LPVOID DataPointer;
			FOLEResourceGuard(STGMEDIUM& InStorage) : StorageMedium(InStorage), DataPointer(GlobalLock(InStorage.hGlobal)) {}
			~FOLEResourceGuard() { GlobalUnlock(StorageMedium.hGlobal); ReleaseStgMedium(&StorageMedium); }
		};

		// Attempt to get plain text or unicode text from the data being dragged in
		STGMEDIUM storageMedium;
		FORMATETC FormatEtc_Ansii = { CF_TEXT, 0, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
		const bool bHaveAnsiText = (pDataObj->QueryGetData(&FormatEtc_Ansii) == S_OK) ? true : false;

		FORMATETC FormatEtc_UNICODE = { CF_UNICODETEXT, 0, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
		const bool bHaveUnicodeText = (pDataObj->QueryGetData(&FormatEtc_UNICODE) == S_OK) ? true : false;

		FORMATETC FormatEtc_File = { CF_HDROP, 0, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
		const bool bHaveFiles = (pDataObj->QueryGetData(&FormatEtc_File) == S_OK) ? true : false;

		StringBuffer<MaxPath> filePath;
		if (bHaveUnicodeText && S_OK == pDataObj->GetData(&FormatEtc_UNICODE, &storageMedium))
		{
			FOLEResourceGuard ResourceGuard(storageMedium);
			filePath.Append(static_cast<TCHAR*>(ResourceGuard.DataPointer));
		}
		if (bHaveAnsiText && S_OK == pDataObj->GetData(&FormatEtc_Ansii, &storageMedium))
		{
			// TODO: support ansi text
			// FOLEResourceGuard ResourceGuard(storageMedium);
			// filePath.Append(static_cast<TCHAR*>(ResourceGuard.DataPointer));
		}
		if (bHaveFiles && S_OK == pDataObj->GetData(&FormatEtc_File, &storageMedium))
		{
			FOLEResourceGuard ResourceGuard(storageMedium);
			const DROPFILES* DropFiles = static_cast<DROPFILES*>(ResourceGuard.DataPointer);

			// pFiles is the offset to the beginning of the file list, in bytes
			LPVOID FileListStart = (BYTE*)ResourceGuard.DataPointer + DropFiles->pFiles;

			if (DropFiles->fWide) // TODO: support ansi filenames
			{
				// Unicode filenames
				// The file list is NULL delimited with an extra NULL character at the end.
				TCHAR* Pos = static_cast<TCHAR*>(FileListStart);
				while (Pos[0] != 0)
				{
					filePath.Append(Pos);
					break; // only care about the first one
				}
			}
		}

		if (!filePath.IsEmpty())
		{
			m_fileName.Clear();
			m_fileName.Append(filePath.data);
			PostNewTrace(false, 0);
		}

		return S_OK;
	}

	void VisualizerWin::PostNewTrace(u32 replay, bool paused)
	{
		KillTimer(m_hwnd, 0);
		PostMessage(m_hwnd, WM_NEWTRACE, replay, paused);
	}

	void VisualizerWin::PostNewTitle(const StringView& title)
	{
#if !defined( __clang_analyzer__ )
		PostMessage(m_hwnd, WM_SETTITLE, 0, (LPARAM)_wcsdup(title.data));
#endif
	}

	void VisualizerWin::PostQuit()
	{
		m_looping = false;
		PostMessage(m_hwnd, WM_USER+666, 0, 0);
	}

	LPCWSTR VisualizerWin::GetClientCursor(POINT point) const
	{
		if (m_contextMenuOpen) return m_contextMenuHover != -1 ? IDC_HAND : IDC_ARROW;
		if (m_selectionPinned && m_processSelected && m_tooltipInteractionReport == &m_processReport && PtInRect(&m_tooltipDetailsRect, point))
			return IDC_HAND;
		if (m_selectionPinned)
		{
			if (PtInRect(&m_tooltipScrollbarTrack, point)) return IDC_ARROW;
			if (GetTooltipSourceLink(point)) return IDC_HAND;
			if (m_tooltipTextReport && PtInRect(&m_tooltipBounds, point)) return IDC_IBEAM;
			return IDC_ARROW;
		}
		if (!m_parentHwnd && m_traceView.sessions.empty())
		{
			RECT start{m_clientWidth / 2, m_clientHeight / 2, m_clientWidth / 2, m_clientHeight / 2};
			InflateRect(&start, 180, 40);
			return PtInRect(&start, point) ? IDC_HAND : IDC_ARROW;
		}
		if (IsClickableHovered()) return IDC_HAND;
		if (m_sessionSelectedIndex < m_traceView.sessions.size())
			for (auto& info : m_traceView.sessions[m_sessionSelectedIndex].infos)
				if (!info.hyperlink.empty()) return IDC_HAND;
		return IDC_ARROW;
	}

	LRESULT VisualizerWin::WinProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
	{
		switch (Msg)
		{
		case WM_SETTITLE:
		{
			auto title = (wchar_t*)lParam;
			SetWindowTextW(hWnd, title);
			free(title);
			break;
		}
		case WM_NEWTRACE:
		{
			if (NewTrace(u32(wParam), lParam != 0))
				SetTimer(m_hwnd, 0, 200, NULL);
			return 0;
		}

		case WM_SYSCOMMAND:
			// Don't send this message through DefWindowProc as it will destroy the window 
			// and GetMessage will stay stuck indefinitely.
			if (wParam == SC_CLOSE)
			{
				PostQuit();
				return 0;
			}
			break;

		case WM_NCLBUTTONDOWN:
		case WM_NCRBUTTONDOWN:
		case WM_NCMBUTTONDOWN:
		case WM_NCLBUTTONDBLCLK:
			CloseContextMenu(false);
			m_selectionPinned = false;
			m_tooltipScroll = 0;
			UnselectAndRedraw();
			break; // Keep native caption dragging, buttons, system menu and maximize.

		case WM_DESTROY:
			PostQuit();
			return 0;

		case WM_ERASEBKGND:
			return 1;

		case WM_PAINT:
		{
			u64 start = GetTime();
			m_tooltipLayoutPending = false;
			m_backend.Paint([&](PaintContext& context, RECT rect)
				{
					PaintAll(context, rect);
#if UBA_DEBUG
					StringBuffer<32> buf;
					buf.Appendf(TC("%llums"), m_lastPaintTimeMs);
					context.SetFont(m_defaultFont);
					context.SetTextColor(m_textColor);
					context.Text(m_clientWidth - 50, m_clientHeight - 50, buf, nullptr);
#endif
				});
			m_lastPaintTimeMs = TimeToMs(GetTime() - start);
			// D2D uses BeginPaint/EndPaint; GDI uses GetDC and leaves validation to
			// this handler. Consume the current update before requesting the next.
			ValidateRect(hWnd, nullptr);
			// Invalidate only after validation, and only while a visible card has work.
			// WM_PAINT is low priority: input/close messages run between layout slices.
			if (m_tooltipLayoutPending && !IsIconic(m_hwnd)) Redraw(false);
			// A frame the backend could not present is repainted shortly after,
			// paced by a timer so a persistently failing device cannot spin.
			if (m_presentFailed)
			{
				m_presentFailed = false;
				SetTimer(m_hwnd, 3, 50, nullptr);
			}
			// DefWindowProc would validate again and erase that continuation,
			// leaving a finished trace stuck on "Preparing diagnostics...".
			return 0;
		}
		case WM_WINDOWPOSCHANGED:
		{
			CaptureWindowedPlacement();
			break;
		}
		case WM_SIZE:
		{
			UpdateClientSize();
			if (m_contentHeight && m_contentHeight + int(m_scrollPosY) < m_clientHeight)
				m_scrollPosY = float(Min(0, m_clientHeight - m_contentHeight));
			if (m_contentWidth && m_contentWidth + int(m_scrollPosX) < m_clientWidth)
				m_scrollPosX = float(Min(0, m_clientWidth - m_contentWidth));
			m_backend.Resize(m_clientPixelWidth, m_clientPixelHeight);
			if (IsActiveWorkView()) SyncActiveWorkView(GetTime(), false);
			UpdateScrollbars(true);
			break;
		}
		case WM_DPICHANGED:
		{
			// Cached text bitmaps were rasterized at the old DPI
			if (UpdateDpi(HIWORD(wParam)))
				DirtyBitmaps(true);
			const RECT& suggested = *reinterpret_cast<const RECT*>(lParam);
			SetWindowPos(m_hwnd, NULL, suggested.left, suggested.top, suggested.right - suggested.left, suggested.bottom - suggested.top, SWP_NOZORDER | SWP_NOACTIVATE);
			UpdateClientSize();
			UpdateScrollbars(true);
			Redraw(false);
			return 0;
		}
		case WM_DPICHANGED_AFTERPARENT:
		{
			if (UpdateDpi(GetDpiForWindow(m_hwnd)))
				DirtyBitmaps(true);
			UpdateClientSize();
			UpdateScrollbars(true);
			Redraw(false);
			return 0;
		}
		case WM_SETTINGCHANGE:
		{
			BOOL animations = TRUE;
			SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
			m_panelAnimationsAllowed = animations && TCV("D2D").Equals(m_backend.GetName());
			if (!m_panelAnimationsAllowed) SyncActiveWorkView(GetTime(), false);
			break;
		}
		case WM_TIMER:
		{
			if (wParam == 3)
			{
				KillTimer(m_hwnd, 3);
				if (!IsIconic(m_hwnd)) Redraw(false);
				break;
			}
			if (wParam == 2)
			{
				u64 now = GetTime();
				bool feedbackVisible = WantsZoomFeedback();
				bool changed = AdvanceZoomFeedback(now);
				if (!IsIconic(m_hwnd) && IsActiveWorkView()) changed = AdvancePanelAnimation(now) || WantsPanelMotion() || changed;
				if (!IsIconic(m_hwnd) && (feedbackVisible || changed))
				{
					UpdateSelection();
					RedrawWindow(m_hwnd, nullptr, nullptr, RDW_INVALIDATE);
				}
				SchedulePanelAnimation(m_panelAnimationActive);
				break;
			}
			if (m_handlingTimer) // This is to prevent hangs caused by message boxes from asserts
				break;
			m_handlingTimer = true;

			bool changed = UpdateTrace();
			if (changed && !IsIconic(m_hwnd))
			{
				UpdateScrollbars(true);

				RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE); // Don't use RDW_UPDATENOW.. it will cause stutter
				u32 waitTime = 60u;//u32(Min(m_lastPaintTimeMs * 5, 200ull));
				if (!m_traceView.finished)
					SetTimer(m_hwnd, 0, waitTime, NULL);
			}

			m_handlingTimer = false;
			break;
		}
		case WM_MOUSEWHEEL:
		{
			if (m_contextMenuOpen) { CloseContextMenu(false); return 0; }
			if (m_dragToScrollCounter > 0) break;
			POINTS p = MAKEPOINTS(lParam); POINT point{p.x, p.y};
			ScreenToClient(hWnd, &point);
			point = ToDip(point);
			bool control = (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) != 0;
			bool shift = (GET_KEYSTATE_WPARAM(wParam) & MK_SHIFT) != 0;
			if (HandleScroll(point, 0, float(GET_WHEEL_DELTA_WPARAM(wParam)), control, shift))
			{
				m_settingsDirty = true;
				if (m_config.parent && m_config.AutoSaveSettings)
					SaveSettings();
			}
			return 0;
		}
		case WM_TRACESCHANGED:
		{
			if (RefreshTraceTabs())
			{
				RecalculateLayout(); Redraw(false);
				if (!m_traceView.finished) SetTimer(m_hwnd, 0, 200, NULL);
			}
			return 0;
		}
		case WM_MOUSEHWHEEL:
		{
			if (m_contextMenuOpen) { CloseContextMenu(false); return 0; }
			if (m_dragToScrollCounter > 0) break;
			POINTS p = MAKEPOINTS(lParam); POINT point{p.x, p.y};
			ScreenToClient(hWnd, &point);
			point = ToDip(point);
			if (HandleScroll(point, -float(GET_WHEEL_DELTA_WPARAM(wParam)), 0, false, false))
			{
				m_settingsDirty = true;
				if (m_config.parent && m_config.AutoSaveSettings)
					SaveSettings();
			}
			return 0;
		}
		case WM_NCHITTEST:
			if (m_parentHwnd)
			{
				LRESULT ht = DefWindowProc(hWnd, Msg, wParam, lParam);
				if (ht == HTVSCROLL || ht == HTHSCROLL)
					return ht;
				return HTCLIENT;
			}
			break;
		case WM_MOUSEMOVE:
		{
			//m_logger.Info(TC("Section: %u"), m_activeSection);

			POINTS p = MAKEPOINTS(lParam);
			POINT pos = ToDip({ p.x, p.y });
			if (m_contextMenuOpen)
			{
				if (UpdateContextMenuHover(pos)) Redraw(false);
				SetCursor(LoadCursorW(nullptr, GetClientCursor(pos)));
				break;
			}
			bool tooltipChanged = UpdateTooltipInteraction(pos);
			if (m_dragToScrollCounter > 0)
			{
				// Positions are DIPs, so take the drag threshold at 96 dpi
				if (!m_dragToScrollMoved && (std::abs(pos.x - m_mouseAnchor.x) >= GetSystemMetricsForDpi(SM_CXDRAG, USER_DEFAULT_SCREEN_DPI) || std::abs(pos.y - m_mouseAnchor.y) >= GetSystemMetricsForDpi(SM_CYDRAG, USER_DEFAULT_SCREEN_DPI)))
				{
					m_dragToScrollMoved = true;
					m_autoScroll = false;
					m_processSelected = false;
					m_errorsSelected = false; m_tooltipSourceLinks.clear(); m_tooltipBounds = {};
					m_sessionSelectedIndex = ~0u;
					m_statsSelected = false;
					m_activeProcessGraphSelected = false;
					m_buttonSelected = ~0u;
					m_traceButtonSelected = ~0u;
					m_timelineSelected = 0;
					m_fetchedFilesSelected = ~0u;
					m_workSelected = false;
					m_hyperLinkSelected.clear();
				}
				if (m_dragToScrollMoved)
				{
					if (m_contentHeight <= m_clientHeight)
						m_scrollPosY = 0;
					else
						m_scrollPosY = Max(Min(m_scrollAtAnchorY + float(pos.y - m_mouseAnchor.y), 0.0f), float(m_clientHeight - m_contentHeight));

					if (m_contentWidth <= m_clientWidth)
						m_scrollPosX = 0;
					else
					{
						int minScroll = m_clientWidth - m_contentWidth;
						m_scrollPosX = Max(Min(m_scrollAtAnchorX + float(pos.x - m_mouseAnchor.x), 0.0f), float(minScroll));
						if (!m_traceView.finished && m_scrollPosX <= float(minScroll))
							m_autoScroll = true;
					}
					UpdateScrollbars(true);
					Redraw(false);
				}
			}
			else
			{
				if (tooltipChanged || UpdateSelection() || m_config.showCursorLine)
					Redraw(false);
			}

			// WM_SETCURSOR precedes WM_MOUSEMOVE. Refresh after hit testing so a
			// header/disclosure gets its hand cursor on this move, not the next one.
			if (!m_dragToScrollCounter) SetCursor(LoadCursorW(nullptr, GetClientCursor(pos)));
			TRACKMOUSEEVENT tme;
			tme.cbSize = sizeof(tme);
			tme.dwFlags = TME_LEAVE;
			tme.hwndTrack = hWnd;
			TrackMouseEvent(&tme);
			m_mouseOverWindow = true;
			break;
		}
		case WM_MOUSELEAVE:
			m_mouseOverWindow = false;
			if (m_tooltipHoveredSource) { m_tooltipHoveredSource = nullptr; Redraw(false); }
			TRACKMOUSEEVENT tme;
			tme.cbSize = sizeof(tme);
			tme.dwFlags = TME_CANCEL;
			tme.hwndTrack = hWnd;
			TrackMouseEvent(&tme);

			if (!m_showPopup)
				UnselectAndRedraw();
			break;

		case WM_KILLFOCUS:
			if (m_contextMenuOpen) CloseContextMenu(false);
			break;

		case WM_MBUTTONDOWN:
		{
			if (m_selectionPinned) break;
			POINTS p = MAKEPOINTS(lParam);
			StartDragToScroll(ToDip({ p.x, p.y }));
			break;
		}

		case WM_LBUTTONDOWN:
		{
			if (m_contextMenuOpen)
			{
				POINTS p = MAKEPOINTS(lParam);
				HandleContextMenuClick(ToDip({p.x, p.y}));
				break;
			}
			// A collapse changes what is under a stationary cursor. Hit-test again before acting.
			{
				POINTS p = MAKEPOINTS(lParam);
				if (HandleTooltipDetailsClick(ToDip({p.x, p.y}))) return 0;
			}
			if (!m_selectionPinned)
			{
				POINTS p = MAKEPOINTS(lParam);
				Visualizer::UpdateSelection(ToDip({p.x, p.y}));
			}
			if (m_selectionPinned)
			{
				POINTS p = MAKEPOINTS(lParam);
				POINT point = ToDip({p.x, p.y});
				Redraw(true); // Refresh link rectangles after a just-received scroll/resize.
				if (BeginTooltipSelection(point, (GetKeyState(VK_SHIFT) & 0x8000) != 0))
				{
					SetFocus(hWnd); SetCapture(hWnd);
					break;
				}
				if (HandlePinnedTooltipClick(point)) break;
				m_selectionPinned = false;
				m_tooltipScroll = 0;
				UnselectAndRedraw();
				break;
			}
			if (HandleTraceControl())
			{
				if (!m_traceView.finished) SetTimer(m_hwnd, 0, 200, NULL);
				return 0;
			}
			if (m_buttonSelected == Button_Help) { SetFocus(hWnd); ShowHelp(); return 0; }
			if (m_buttonSelected == Button_FilterCompact) { SetFocus(hWnd); ToggleFilterCompactView(); m_settingsDirty = true; return 0; }
			if (m_buttonSelected == Button_Layers) { ShowLayersMenu(); return 0; }
			if (m_buttonSelected == Button_TraceMore) { auto r = m_traceMoreRect; SendMessage(hWnd, WM_SHOWMENU, 3, MAKELPARAM(r.left, r.bottom)); return 0; }
			if (m_buttonSelected == Button_Options) { auto r = GetSummaryButtonRect(Button_Options); OpenMenu(VisualizerMenuKind::Options, {r.left, r.bottom}); return 0; }
			if (!m_parentHwnd && m_traceView.sessions.empty())
			{
				int centerHrz = m_clientWidth/2;
				int centerVrt = m_clientHeight/2;
				RECT r = { centerHrz, centerVrt, centerHrz, centerVrt };
				InflateRect(&r, 180, 40);
				POINTS p = MAKEPOINTS(lParam);
				if (PtInRect(&r, ToDip({ p.x, p.y })))
				{
					OPENFILENAME ofn;
					tchar szFile[MAX_PATH] = TC("");
					ZeroMemory(&ofn, sizeof(ofn));
					ofn.lStructSize = sizeof(ofn);
					ofn.hwndOwner = m_hwnd;
					ofn.lpstrFilter = L"Uba Files\0*.uba\0All Files\0*.*\0";
					ofn.lpstrFile = szFile;
					ofn.nMaxFile = MAX_PATH;
					ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;

					if (GetOpenFileName(&ofn))
					{
						m_fileName.Append(szFile);
						PostNewTrace(0, false);
					}
				}
				break;
			}

			if (m_sessionCollapseSelected && m_sessionSelectedIndex != ~0u)
			{
				ToggleSession(m_sessionSelectedIndex);
				break;
			}
			if (m_buttonSelected < VisualizerFlag_Count)
			{
				bool* values = &m_config.showProgress;
				values[m_buttonSelected] = !values[m_buttonSelected];
				m_settingsDirty = true;

				PaintContext* context = m_backend.CreateContext(m_clientWidth, m_clientHeight);
				HitTestResult res;
				HitTest(res, *context, { -1, -1 });
				m_backend.DeleteContext(context);
				UpdateScrollbars(true);
				Redraw(false);
			}
			else if (m_timelineSelected != 0)
			{
				if (!m_client) // Does not work for network streams
				{
					float timelineSelected = Max(m_timelineSelected, 0.0f);
					u64 time = MsToTime(u64(timelineSelected * 1000.0));
					if (!Seek(time))
						return 0;
					if (!m_paused && !m_traceView.finished)
						SetTimer(m_hwnd, 0, 200, NULL);

					HitTestResult res;
					PaintContext* context = m_backend.CreateContext(m_clientWidth, m_clientHeight);
					HitTest(res, *context, { -1, -1 });
					m_backend.DeleteContext(context);

					m_scrollPosX = Min(Max(m_scrollPosX, float(m_clientWidth - m_contentWidth)), 0.0f);
					m_scrollPosY = Min(0.0f, Max(m_scrollPosY, float(m_clientHeight - m_contentHeight)));
					UpdateAutoscroll();

					UpdateScrollbars(true);
					Redraw(true);
				}
			}
			else if (!m_hyperLinkSelected.empty())
			{
				OpenSelectedHyperLink();
			}
			else
			{
				POINTS p = MAKEPOINTS(lParam);
				StartDragToScroll(ToDip({ p.x, p.y }));
			}
			break;
		}

		case WM_LBUTTONDBLCLK:
		{
			if (m_contextMenuOpen)
			{
				POINTS p = MAKEPOINTS(lParam);
				HandleContextMenuClick(ToDip({p.x, p.y}));
				break;
			}
			if (m_selectionPinned) break;
			POINTS p = MAKEPOINTS(lParam);
			POINT point = ToDip({p.x, p.y});
			Visualizer::UpdateSelection(point);
			if (m_errorsSelected || m_processSelected || m_workSelected || m_sessionInfoSelected || m_statsSelected || m_activeProcessGraphSelected)
			{
				StopDragToScroll();
				m_tooltipAnchor = point;
				m_selectionPinned = true;
				Redraw(false);
			}
			else StartDragToScroll(point);
			break;
		}

		case WM_SETCURSOR:
		{
			if (LOWORD(lParam) != HTCLIENT) break; // Preserve native resize/caption cursors.
			POINT point; GetCursorPos(&point); ScreenToClient(hWnd, &point);
			SetCursor(LoadCursorW(nullptr, GetClientCursor(ToDip(point))));
			return TRUE; // Do not let default processing replace the selected cursor.
		}
		case WM_LBUTTONUP:
		{
			if (m_contextMenuOpen) break;
			POINTS p = MAKEPOINTS(lParam);
			if (EndTooltipSelection(ToDip({p.x, p.y}))) { ReleaseCapture(); break; }
			if (!(m_buttonSelected != ~0u || m_timelineSelected != 0))
			{
				StopDragToScroll();
			}
			break;
		}
		case WM_CAPTURECHANGED:
			m_tooltipSelecting = false; m_tooltipPressedSource = {};
			m_tooltipScrollbarPressed = m_tooltipScrollbarDragging = false;
			break;

		case WM_EXECUTEMENU:
		case WM_SHOWMENU:
		case WM_RBUTTONUP:
		{
			// WM_SHOWMENU carries a layout (DIP) point, WM_RBUTTONUP a pixel one
			POINT point;
			point.x = LOWORD(lParam);
			point.y = HIWORD(lParam);
			if (Msg == WM_RBUTTONUP)
			{
				point = ToDip(point);
				if (m_selectionPinned) Redraw(true);
				else Visualizer::UpdateSelection(point);
				OpenContextMenu(point);
				break;
			}
			if (Msg == WM_SHOWMENU)
			{
				OpenMenu(wParam == 1 ? VisualizerMenuKind::View : wParam == 3 ? VisualizerMenuKind::Traces : VisualizerMenuKind::Options, point);
				break;
			}
			u32 command = u32(wParam);
			if (command >= Popup_TraceFirst && command - Popup_TraceFirst < m_traceMenuKeys.size())
			{
				TString key = m_traceMenuKeys[command - Popup_TraceFirst];
				m_pendingAutoTraceKey.clear();
				if (ActivateTraceTab(key) && !m_traceView.finished) SetTimer(hWnd, 0, 200, NULL);
			}
			if (command == Popup_Help) { ShowHelp(); return 0; }
			if (command == Popup_BuildStats) { ShowBuildStats(); return 0; }
			if (command >= Popup_GraphCompact && command <= Popup_GraphTall)
			{
				SetGraphHeight(int(GraphHeightPresets[command - Popup_GraphCompact]));
				m_settingsDirty = true;
			}
			if (command >= Popup_LayerFirst && command <= Popup_LayerLast)
			{
				bool* flags = &m_config.showProgress;
				flags[command - Popup_LayerFirst] = !flags[command - Popup_LayerFirst];
				m_settingsDirty = true;
				UpdateScrollbars(true);
				Redraw(false);
			}
			switch (command)
			{
			case Popup_PinTrace: ToggleTracePin(m_currentTraceKey); break;
			case Popup_PinDetails:
				GetCursorPos(&m_tooltipAnchor);
				ScreenToClient(m_hwnd, &m_tooltipAnchor);
				m_tooltipAnchor = ToDip(m_tooltipAnchor);
				m_selectionPinned = true;
				Redraw(false);
				break;
			case Popup_ExpandAll: SetAllSessionsCollapsed(false); break;
			case Popup_CollapseAll: SetAllSessionsCollapsed(true); break;
			case Popup_ToggleSession: ToggleSession(m_sessionSelectedIndex); break;
			case Popup_AutoCollapseDisconnected:
				m_config.AutoCollapseDisconnected = !m_config.AutoCollapseDisconnected;
				m_settingsDirty = true;
				UpdateScrollbars(true);
				Redraw(false);
				break;
			case Popup_CollapseNewHelpers:
				SetCollapseNewHelpers(!m_config.CollapseNewHelpers);
				m_settingsDirty = true;
				break;
			case Popup_AutoShowFirstError:
				m_config.AutoShowFirstError = !m_config.AutoShowFirstError;
				m_settingsDirty = true;
				break;
			case Popup_Overview:
			case Popup_MinimalPanel:
				SetActiveWorkView(command == Popup_MinimalPanel);
				m_settingsDirty = true;
				break;
			case Popup_AnimatePanel:
				m_config.AnimateActiveWork = !m_config.AnimateActiveWork;
				m_settingsDirty = true;
				SyncActiveWorkView(GetTime(), m_config.AnimateActiveWork);
				Redraw(false);
				break;
			case Popup_CompactView:
				if (IsActiveWorkView()) { SetActiveWorkView(false); m_config.CompactView = true; }
				else m_config.CompactView = !m_config.CompactView;
				m_settingsDirty = true;
				UpdateProcessFont();
				UpdateScrollbars(true);
				Redraw(false);
				break;
			case Popup_SaveAs:
			{
				OPENFILENAME ofn;
				TCHAR szFile[260] = { 0 };

				// Initialize OPENFILENAME
				ZeroMemory(&ofn, sizeof(ofn));
				ofn.lStructSize = sizeof(ofn);
				ofn.hwndOwner = hWnd;
				ofn.lpstrFile = szFile;
				ofn.nMaxFile = sizeof(szFile);
				ofn.lpstrDefExt = TC("uba");
				ofn.lpstrFilter = TC("Uba\0*.uba\0All\0*.*\0");
				ofn.nFilterIndex = 1;
				ofn.lpstrFileTitle = NULL;
				ofn.nMaxFileTitle = 0;
				ofn.lpstrInitialDir = NULL;
				//ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
				if (GetSaveFileName(&ofn))
					m_trace.SaveAs(ofn.lpstrFile);
				break;
			}
			case Popup_ShowProcessText:
				m_config.ShowProcessText = !m_config.ShowProcessText;
				m_settingsDirty = true;
				Redraw(true);
				break;
			case Popup_ShowReadWriteColors:
				m_config.ShowReadWriteColors = !m_config.ShowReadWriteColors;
				m_settingsDirty = true;
				DirtyBitmaps(false);
				Redraw(true);
				break;
			case Popup_ScaleHorizontalWithScrollWheel:
				m_config.ScaleHorizontalWithScrollWheel = !m_config.ScaleHorizontalWithScrollWheel;
				m_settingsDirty = true;
				break;
			case Popup_ShowAllTraces:
				m_config.ShowAllTraces = !m_config.ShowAllTraces;
				m_settingsDirty = true;
				break;
			case Popup_SortActiveRemoteSessions:
				m_config.SortActiveRemoteSessions = !m_config.SortActiveRemoteSessions;
				m_settingsDirty = true;
				Redraw(true);
				break;
			case Popup_AutoScaleHorizontal:
				SetAutoScaleHorizontal(!m_config.AutoScaleHorizontal, true);
				if (m_config.AutoScaleHorizontal) { m_autoScroll = true; UpdateAutoscroll(); RecalculateLayout(); }
				m_settingsDirty = true;
				UpdateScrollbars(true);
				Redraw(true);
				break;
			case Popup_LockTimelineToBottom:
				m_config.LockTimelineToBottom = !m_config.LockTimelineToBottom;
				m_settingsDirty = true;
				Redraw(true);
				break;
			case Popup_DarkMode:
			{
				m_config.DarkMode = !m_config.DarkMode;
				m_settingsDirty = true;
				UpdateDefaultFont();
				UpdateProcessFont();
				DirtyBitmaps(true);
				UpdateTheme();
				Redraw(true);
				break;
			}
			case Popup_AutoSaveSettings:
				m_config.AutoSaveSettings = !m_config.AutoSaveSettings;
				m_settingsDirty = true;
				break;

			case Popup_Replay:
				PostNewTrace(1, false);
				break;

			case Popup_Play:
				Pause(false);
				break;

			case Popup_Pause:
				Pause(true);
				break;

			case Popup_JumpToEnd:
				m_traceView.finished = true;
				PostNewTrace(0, false);
				break;

			case Popup_SaveSettings:
				SaveSettings();
				break;

			case Popup_OpenSettings:
				SaveSettings();
				ShellExecuteW(NULL, L"open", m_config.filename.c_str(), NULL, NULL, SW_SHOW);
				break;

			case Popup_Quit: // Quit
				PostQuit();
				break;

			case Popup_IncreaseFontSize:
				ChangeFontSize(1);
				break;
			case Popup_DecreaseFontSize:
				ChangeFontSize(-1);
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
			}

			RecalculateLayout();
			if (m_settingsDirty && m_config.AutoSaveSettings)
				SaveSettings();
			UnselectAndRedraw();
			break;
		}

		case WM_MBUTTONUP:
		{
			StopDragToScroll();
			//m_processSelected = false;
			break;
		}
		case WM_KEYDOWN:
		{
			if (m_contextMenuOpen)
			{
				if (wParam == VK_ESCAPE) CloseContextMenu(true);
				return 0;
			}
			if (wParam == VK_F1) { ShowHelp(); return 0; }
			if (m_selectionPinned && m_tooltipTextReport && (GetKeyState(VK_CONTROL) & 0x8000))
			{
				if (wParam == 'A') { SelectAllTooltipText(); return 0; }
				if (wParam == 'C') { auto text = GetTooltipCopyText(); if (!text.empty()) CopyTextToClipboard(text); return 0; }
			}
			if (m_selectionPinned)
			{
				if (wParam == VK_ESCAPE) { m_selectionPinned = false; m_tooltipScroll = 0; UnselectAndRedraw(); }
				return 0; // A details/help card owns keyboard input, not the view behind it.
			}
			if (wParam == VK_TAB && (GetKeyState(VK_CONTROL) & 0x8000))
			{
				SetActiveWorkView(!IsActiveWorkView()); m_settingsDirty = true;
				break;
			}
			if (wParam == 'L' && (GetKeyState(VK_CONTROL) & 0x8000))
			{
				ShowLayersMenu();
				break;
			}
			if (wParam == VK_SPACE && m_filterString.empty())
				Pause(!m_paused);
			if (wParam == VK_ADD)
				SetReplaySpeed(Max(1u, m_replay) + 1);
			if (wParam == VK_SUBTRACT)
				SetReplaySpeed(Max(1u, m_replay) - 1);
			if (wParam == VK_ESCAPE)
			{
				m_selectionPinned = false;
				m_tooltipScroll = 0;
				Unselect();
				m_filterString.clear();
				FilterChanged();
			}
			if (wParam == VK_BACK)
				if (!m_filterString.empty())
				{
					m_filterString.resize(m_filterString.size() -1);
					FilterChanged();
				}
			break;
		}
		case WM_KEYUP:
			if (wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL) EndScrollZoomGesture();
			break;
		case WM_CHAR:
		{
			tchar c = static_cast<tchar>(wParam);
			// TranslateMessage emits control characters even when WM_KEYDOWN handled
			// the shortcut. In particular Ctrl+C's ETX (3) must never fall through
			// into WM_VSCROLL, where the same value means SB_PAGEDOWN.
			if (!m_selectionPinned && !m_contextMenuOpen && (c > 32 || (c == 32 && !m_filterString.empty())))
			{
				m_filterString += c;
				FilterChanged();
			}
			return 0;
		}
		case WM_VSCROLL:
		{
			float oldScrollY = m_scrollPosY;

			// HIWORD(wParam) only carries 16-bits, so use GetScrollInfo for larger scroll areas
			SCROLLINFO scrollInfo = {};
			scrollInfo.cbSize = sizeof(scrollInfo);
			scrollInfo.fMask = SIF_TRACKPOS;
			GetScrollInfo(m_hwnd, SB_VERT, &scrollInfo);

			switch (LOWORD(wParam))
			{
			case SB_THUMBTRACK:
			case SB_THUMBPOSITION:
				m_scrollPosY = -float(scrollInfo.nTrackPos);
				break;
			case SB_PAGEDOWN:
				m_scrollPosY = m_scrollPosY - float(m_clientHeight);
				break;
			case SB_PAGEUP:
				m_scrollPosY = m_scrollPosY + float(m_clientHeight);
				break;
			case SB_LINEDOWN:
				m_scrollPosY -= 30;
				break;
			case SB_LINEUP:
				m_scrollPosY += 30;
				break;
			}
			m_scrollPosY = Min(Max(m_scrollPosY, float(m_clientHeight - m_contentHeight)), 0.0f);

			if (oldScrollY != m_scrollPosY)
			{
				UpdateScrollbars(true);
				Redraw(false);
			}
			return 0;
		}
		case WM_HSCROLL:
		{
			float oldScrollX = m_scrollPosX;
			bool autoScroll = false;

			// HIWORD(wParam) only carries 16-bits, so use GetScrollInfo for larger scroll areas
			SCROLLINFO scrollInfo = {};
			scrollInfo.cbSize = sizeof(scrollInfo);
			scrollInfo.fMask = SIF_TRACKPOS;
			GetScrollInfo(m_hwnd, SB_HORZ, &scrollInfo);

			int right = m_clientWidth;

			switch (LOWORD(wParam))
			{
			case SB_THUMBTRACK:
				m_scrollPosX = -float(scrollInfo.nTrackPos);
				if (m_contentWidthWhenThumbTrack == 0)
					m_contentWidthWhenThumbTrack = m_contentWidth;
				break;
			case SB_THUMBPOSITION:
				autoScroll = m_contentWidthWhenThumbTrack - right <= HIWORD(wParam) + 10;
				m_contentWidthWhenThumbTrack = 0;
				m_scrollPosX = -float(scrollInfo.nTrackPos);
				break;
			case SB_PAGEDOWN:
				m_scrollPosX = m_scrollPosX - float(right);
				break;
			case SB_PAGEUP:
				m_scrollPosX = m_scrollPosX + float(right);
				break;
			case SB_LINEDOWN:
				m_scrollPosX -= 30;
				break;
			case SB_LINEUP:
				m_scrollPosX += 30;
				break;
			case SB_ENDSCROLL:
				return 0;
			}

			int minScroll = right - m_contentWidth;
			m_autoScroll = !m_traceView.finished && (m_scrollPosX <= float(minScroll) || autoScroll);
			m_scrollPosX = Min(Max(m_scrollPosX, float(right - m_contentWidth)), 0.0f);

			if (oldScrollX != m_scrollPosX)
			{
				UpdateScrollbars(true);
				Redraw(false);
			}
			return 0;
		}
		}
		return DefWindowProc(hWnd, Msg, wParam, lParam);
	}

	LRESULT CALLBACK VisualizerWin::StaticWinProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
	{
		VisualizerWin* thisPtr;
		if (Msg == WM_CREATE)
		{
			LPCREATESTRUCT pcs = (LPCREATESTRUCT)lParam;
			thisPtr = (VisualizerWin*)pcs->lpCreateParams;
			SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)thisPtr);
		}
		else
			thisPtr = (VisualizerWin*)GetWindowLongPtr(hWnd, GWLP_USERDATA);

		if (thisPtr && hWnd == thisPtr->m_hwnd)
			return thisPtr->WinProc(hWnd, Msg, wParam, lParam);
		else
			return DefWindowProc(hWnd, Msg, wParam, lParam);
	}
}
