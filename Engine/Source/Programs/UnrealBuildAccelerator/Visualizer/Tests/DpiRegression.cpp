// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if PLATFORM_WINDOWS

// Raster-check the production GDI label path and embed the real executable in hosts of each DPI awareness.
// Run with ReplayRegression.ps1 -WithWindows -TestSource DpiRegression.cpp -TestArguments <visualizer.exe>,<config.toml>.
// The config must disable AutoSaveSettings; the trace argument is unused.
#include "Windows/UbaVisualizerWin.h"
#include "Windows/UbaVisualizerBackendGDI.h"
#include "UbaLogger.h"
#include <shellscalingapi.h>
#include <cstdio>
#include <cstdlib>

#pragma comment(lib, "Shcore.lib")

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
	fprintf(stderr, "FAIL: %s (Win32 error %lu)\n", message, ::GetLastError());
	exit(1);
}

static void CheckGdiLabels()
{
	TestLogger logger;
	VisualizerConfig config(TC(""));
	config.useGDI = true;
	VisualizerWin owner(config, logger);
	auto& backend = static_cast<VisualizerBackendGDI&>(owner.m_backend);
	constexpr int width = 1200, height = 300;
	HDC dc = CreateCompatibleDC(nullptr);
	BITMAPINFO info{};
	info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
	void* raw = nullptr;
	HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
	Check(bitmap && raw, "create GDI raster target");
	auto oldBitmap = SelectObject(dc, bitmap);
	SetBkMode(dc, TRANSPARENT);
	Check(SetGraphicsMode(dc, GM_ADVANCED) != 0, "enable logical drawing coordinates");
	int checked = 0;
	for (u32 dpi : {96u, 120u, 144u, 192u, 288u, 96u})
	{
		owner.UpdateDpi(dpi);
		float scale = owner.m_dpiScale;
		XFORM transform{scale, 0, 0, scale, 0, 0};
		Check(SetWorldTransform(dc, &transform), "apply DPI transform");
		for (const tchar* family : {TC("Segoe UI"), TC("Consolas"), TC("Arial")})
		{
			VisualizerBackend::Font font;
			font.handle = backend.CreateFont(family, 18, false);
			auto oldFont = SelectObject(dc, font.handle);
			for (const tchar* label : {TC("UHT"), TC("Memory.cpp"), TC("gjpqy"), TC("[]()")})
			{
				memset(raw, 0, width * height * sizeof(u32));
				VisualizerBackendGDI::PaintContextGDI context(backend, nullptr, dc, {width, height});
				context.SetFont(font, false);
				context.SetTextColor(RGB(255, 255, 255));
				RECT bar{20, 20, 380, 60};
				context.TextInBar(23, bar, ToView(label));
				GdiFlush();
				int top = int(bar.top * scale), bottom = int(bar.bottom * scale);
				int first = height, last = -1;
				auto pixels = static_cast<const u32*>(raw);
				for (int y = top; y < bottom; ++y)
				for (int x = int(bar.left * scale); x < int(bar.right * scale); ++x)
					if (pixels[y * width + x] & 0xffffff)
					{
						first = Min(first, y);
						last = Max(last, y);
					}
				Check(last >= first, "scaled label is visible");
				int imbalance = abs((first - top) - (bottom - 1 - last));
				// Layout rounds to whole DIPs and GDI rounds again to physical pixels.
				if (imbalance > int(ceilf(scale)) + 1)
				{
					wprintf(L"DPI %u, font %s, label %s: padding %d/%d pixels\n", dpi, family, label, first - top, bottom - 1 - last);
					Check(false, "GDI label remains vertically centered at the new DPI");
				}
				++checked;
			}
			SelectObject(dc, oldFont);
			backend.DeleteFont(font.handle);
		}
	}
	SelectObject(dc, oldBitmap);
	DeleteObject(bitmap);
	DeleteDC(dc);
	printf("PASS: %d GDI raster cases at 100/125/150/200/300%% and back to 100%%\n", checked);
}

static HWND s_child;
static LRESULT CALLBACK HostProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == 0x0444)
	{
		s_child = reinterpret_cast<HWND>(lParam);
		return 0;
	}
	return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void CheckEmbedding(const tchar* exe, const tchar* configPath)
{
	TestLogger logger;
	VisualizerConfig config(configPath);
	Check(config.Load(logger) && !config.AutoSaveSettings, "test config disables saving user settings");
	WNDCLASSW windowClass{};
	windowClass.lpfnWndProc = HostProc;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.lpszClassName = L"UbaDpiRegressionHost";
	Check(RegisterClassW(&windowClass) != 0, "register embedding host");
	for (auto awareness : {DPI_AWARENESS_CONTEXT_UNAWARE, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE,
		DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2})
	for (bool gdi : {false, true})
	{
		auto previous = SetThreadDpiAwarenessContext(awareness);
		Check(previous != nullptr, "set host DPI awareness");
		HWND host = CreateWindowExW(0, windowClass.lpszClassName, L"UBA DPI regression", WS_OVERLAPPEDWINDOW,
			0, 0, 800, 600, nullptr, nullptr, windowClass.hInstance, nullptr);
		Check(host != nullptr, "create hidden host");
		s_child = nullptr;
		StringBuffer<32768> command;
		command.Appendf(L"\"%s\" -nocopy -parent=%llx -config=\"%s\" -listen=DpiRegression-%lu %s",
			exe, u64(uintptr_t(host)), configPath, ::GetCurrentProcessId(), gdi ? L"-gdi" : L"-d2d");
		STARTUPINFOW startup{};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESHOWWINDOW;
		startup.wShowWindow = SW_HIDE;
		PROCESS_INFORMATION process{};
		Check(CreateProcessW(exe, command.data, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process), "launch visualizer child");
		CloseHandle(process.hThread);
		// Wait on the real attachment handshake or process exit, without polling or sleeping.
		while (!s_child)
		{
			DWORD event = MsgWaitForMultipleObjects(1, &process.hProcess, FALSE, INFINITE, QS_ALLINPUT);
			Check(event == WAIT_OBJECT_0 + 1, "visualizer stays alive until attachment");
			MSG message;
			while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
			{
				TranslateMessage(&message);
				DispatchMessageW(&message);
			}
		}
		Check(GetParent(s_child) == host && (GetWindowLongW(s_child, GWL_STYLE) & WS_CHILD), "visualizer is a real child window");
		Check(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(s_child), GetWindowDpiAwarenessContext(host)), "child adopts exact host DPI context");
		Check(GetDpiForWindow(s_child) == GetDpiForWindow(host), "child uses host DPI");
		PROCESS_DPI_AWARENESS processAwareness;
		Check(SUCCEEDED(GetProcessDpiAwareness(process.hProcess, &processAwareness)) && processAwareness == PROCESS_PER_MONITOR_DPI_AWARE,
			"embedding does not force-reset the process DPI default");
		for (int size : {600, 900, 600})
		{
			Check(SetWindowPos(s_child, nullptr, 0, 0, size, 400, SWP_NOZORDER | SWP_NOACTIVATE), "host sizes its child");
			RECT rect;
			Check(GetWindowRect(s_child, &rect) && rect.right - rect.left == size && rect.bottom - rect.top == 400, "child preserves host dimensions");
		}
		PostMessageW(s_child, WM_CLOSE, 0, 0);
		// Pump cross-process window messages until the child exits.
		while (MsgWaitForMultipleObjects(1, &process.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
		{
			MSG message;
			while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
		}
		DWORD exitCode = ~0u;
		Check(GetExitCodeProcess(process.hProcess, &exitCode) && exitCode == 0, "visualizer exits cleanly");
		CloseHandle(process.hProcess);
		DestroyWindow(host);
		SetThreadDpiAwarenessContext(previous);
		printf("PASS: host context %lld, %s: matching awareness/DPI, resize, process default and clean exit\n", (long long)(intptr_t)awareness, gdi ? "GDI" : "D2D");
		fflush(stdout);
	}
	UnregisterClassW(windowClass.lpszClassName, windowClass.hInstance);
}

int wmain(int argc, wchar_t** argv)
{
	Check(argc == 4, "arguments: <trace> <visualizer.exe> <config.toml>");
	CheckGdiLabels();
	CheckEmbedding(argv[2], argv[3]);
	return 0;
}

#endif