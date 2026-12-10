// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaNetworkClient.h"
#include "UbaTraceReader.h"
#include "UbaVisualizer.h"
#include <Ole2.h>

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	class VisualizerWin : public Visualizer, public IDropTarget
	{
	public:
		VisualizerWin(VisualizerConfig& config, Logger& logger);
		~VisualizerWin();

		bool ShowUsingListener(const wchar_t* channelName);
		bool ShowUsingNamedTrace(const wchar_t* namedTrace);
		bool ShowUsingSocket(NetworkBackend& backend, const wchar_t* host, u16 port = DefaultPort);
		bool ShowUsingFile(const wchar_t* fileName, u32 replay);

		bool HasWindow();
		HWND GetHwnd();
		void Lock(bool lock);

	//private:
		bool StartHwndThread();
		virtual void PaintEmptyScreen(PaintContext& context) override;
		virtual void FinishIncompatible() override;

		void CopyTextToClipboard(const TString& str) override;
		void MarkSettingsDirty() override { m_settingsDirty = true; if (m_config.AutoSaveSettings) SaveSettings(); }
		void ExecutePlatformMenuCommand(u32 command) override;
		virtual bool UpdateSelection() override;
		virtual void UpdateScrollbars(bool redraw) override;
		void ThreadLoop();
		void Pause(bool pause);
		void StartDragToScroll(const POINT& anchor);
		void StopDragToScroll();
		void SaveSettings();
		void CaptureWindowedPlacement();
		void ShowLayersMenu();
		bool OpenSourceFile(const SourceLocation& source) override;
		bool OpenHyperLink(const TString& url) override;

		void ChangeFontSize(int offset);
		virtual void GetFontMetrics(int& outFh, int& outOffset, int height) override;
		virtual void Redraw(bool now) override;
		virtual void StopUpdate() override;
		bool HasFocus() const override;
		virtual void SchedulePanelAnimation(bool animate) override;
		void UpdateTheme();

		// Layout, hit testing and m_clientWidth/Height are in DIPs (96 dpi units); backends scale to the window's pixel size
		bool UpdateDpi(u32 dpi);
		void UpdateClientSize();
		POINT ToDip(POINT pixels) const;
		POINT ToPixels(POINT dips) const;
		LPCWSTR GetClientCursor(POINT point) const;

		// IUnknown interface
		virtual HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override;
		virtual ULONG STDMETHODCALLTYPE AddRef(void) override;
		virtual ULONG STDMETHODCALLTYPE Release(void) override;
		// IDropTarget interface
		virtual HRESULT STDMETHODCALLTYPE DragEnter(__RPC__in_opt IDataObject* pDataObj, ::DWORD grfKeyState, POINTL pt, __RPC__inout::DWORD* pdwEffect) override;
		virtual HRESULT STDMETHODCALLTYPE DragOver(::DWORD grfKeyState, POINTL pt, __RPC__inout::DWORD* pdwEffect) override;
		virtual HRESULT STDMETHODCALLTYPE DragLeave(void) override;
		virtual HRESULT STDMETHODCALLTYPE Drop(__RPC__in_opt IDataObject* pDataObj, ::DWORD grfKeyState, POINTL pt, __RPC__inout::DWORD* pdwEffect) override;

		ULONG m_OLEReferenceCount = 0;

		u64 m_lastPaintTimeMs = 0;

		Atomic<bool> m_looping = false;
		HWND m_hwnd = 0;
		HWND m_parentHwnd = 0;

		u32 m_dpi = 96;
		float m_dpiScale = 1.0f;
		int m_clientPixelWidth = 0;
		int m_clientPixelHeight = 0;

		int m_contentWidthWhenThumbTrack = 0;

		bool m_isInPaint = false;

		bool m_showPopup = false;
		bool m_locked = false;
		bool m_handlingTimer = false;
		bool m_presentFailed = false; // Set by the backend when a painted frame was not presented.
		u32 m_panelTimerInterval = 0;
		bool m_settingsDirty = false;
		// Placement while restored, so maximizing does not overwrite what gets saved. Size is converted with the scale in
		// effect when it was captured, since the window's dpi can change while maximized and the capture is skipped there
		int m_windowedX = 0;
		int m_windowedY = 0;
		u32 m_windowedWidth = 0; // DIPs, zero until captured
		u32 m_windowedHeight = 0;

		POINT m_mouseAnchor = {};
		float m_scrollAtAnchorX = 0;
		float m_scrollAtAnchorY = 0;
		int m_dragToScrollCounter = 0;
		bool m_dragToScrollMoved = false;

		bool m_horizontalScrollBarEnabled = true;
		bool m_verticalScrollBarEnabled = true;

		Thread m_thread;

		void PostNewTrace(u32 replay, bool paused);
		virtual void PostNewTitle(const StringView& title);
		void PostQuit();
		LRESULT WinProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
		static LRESULT CALLBACK StaticWinProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);

		struct PaintContextWin;
		friend class VisualizerBackendGDI;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
