// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Run the actual Win32 key/character handlers without a window, parent or clipboard changes.
#include "Windows/UbaVisualizerWin.h"
#include "UbaLogger.h"
#include <cstdio>
#include <cstdlib>

using namespace uba;
struct KeyboardLogger : Logger
{
	void BeginScope() override {} void EndScope() override {}
	void Log(LogEntryType, const tchar*, u32) override {}
};
struct KeyboardView : VisualizerWin
{
	using VisualizerWin::VisualizerWin;
	int redraws = 0, scrollbarUpdates = 0;
	int copies = 0; TString copied;
	void Redraw(bool) override { ++redraws; }
	void UpdateScrollbars(bool) override { ++scrollbarUpdates; }
	void CopyTextToClipboard(const TString& text) override { ++copies; copied = text; }
};
static void Check(bool result, const char* message)
{
	if (result) return;
	fprintf(stderr, "FAIL: %s\n", message); exit(1);
}

int wmain()
{
	KeyboardLogger logger; VisualizerConfig config(TC("")); KeyboardView view(config, logger);
	view.m_clientWidth = 1100; view.m_clientHeight = 600;
	view.m_contentWidth = 8000; view.m_contentHeight = 6000;
	view.m_scrollPosX = -120; view.m_scrollPosY = -300;
	view.m_zoomValue = .85f; view.m_config.horizontalScaleValue = 2.5f; view.m_config.boxHeight = 22;
	view.m_selectionPinned = true; view.m_processSelected = true;
	view.m_processReport.copyText = TC("CreateFile\t42\t3ms");
	view.m_tooltipTextReport = view.m_tooltipInteractionReport = &view.m_processReport;
	view.m_tooltipSelectionStart = 0; view.m_tooltipSelectionEnd = 10;
	// TranslateMessage emits ETX (3) for Ctrl+C. It must not become SB_PAGEDOWN (also 3).
	view.WinProc(nullptr, WM_CHAR, 3, 1);
	Check(view.m_scrollPosX == -120 && view.m_scrollPosY == -300, "Ctrl+C character must not enter scrollbar handling or move the viewport");
	Check(view.m_zoomValue == .85f && view.m_config.horizontalScaleValue == 2.5f && view.m_config.boxHeight == 22, "Ctrl+C preserves all process zoom settings");
	Check(view.m_selectionPinned && view.GetTooltipCopyText() == TC("CreateFile"), "Ctrl+C character keeps pinned text selected");
	Check(!view.redraws && !view.scrollbarUpdates && view.m_filterString.empty(), "control character performs no redraw, layout or filtering work");
	BYTE saved[256]; Check(GetKeyboardState(saved) != 0, "read this test thread's keyboard state");
	BYTE keys[256] = {}; keys[VK_CONTROL] = keys[VK_LCONTROL] = 0x80;
	Check(SetKeyboardState(keys) != 0, "set only the test thread's Ctrl modifier (no SendInput)");
	for (bool activeWork : {false, true})
	for (auto* report : {&view.m_processReport, &view.m_sessionReport, &view.m_graphReport, &view.m_workReport, &view.m_errorReport, &view.m_helpReport, &view.m_buildStatsReport})
	{
		view.m_config.ActiveWorkView = activeWork;
		report->copyText = TC("CreateFile\t42\t3ms");
		view.m_tooltipTextReport = view.m_tooltipInteractionReport = report;
		view.m_tooltipSelectionStart = 0; view.m_tooltipSelectionEnd = 10;
		int copies = view.copies, redraws = view.redraws;
		for (int repeat = 0; repeat < 3; ++repeat)
		{
			Check(view.WinProc(nullptr, WM_KEYDOWN, 'C', 1) == 0, "copy shortcut is consumed");
			view.WinProc(nullptr, WM_CHAR, 3, 1);
		}
		Check(view.copies == copies + 3 && view.copied == TC("CreateFile"), "repeated Ctrl+C still dispatches exact selected text to the clipboard sink");
		Check(view.redraws == redraws, "copy and translated control characters do not redraw");
		Check(view.WinProc(nullptr, WM_KEYDOWN, 'A', 1) == 0, "select-all shortcut is consumed");
		redraws = view.redraws; view.WinProc(nullptr, WM_CHAR, 1, 1);
		Check(view.redraws == redraws && view.GetTooltipCopyText() == report->copyText, "Ctrl+A translated character does not scroll or discard selection");
		view.WinProc(nullptr, WM_KEYDOWN, 'C', 1); view.WinProc(nullptr, WM_CHAR, 3, 1);
		Check(view.copied == report->copyText, "copy after select-all retains complete tooltip text");
		Check(view.m_scrollPosX == -120 && view.m_scrollPosY == -300 && !view.scrollbarUpdates, "shortcuts never enter the scrollbar handler in either view");
		Check(view.m_zoomValue == .85f && view.m_config.horizontalScaleValue == 2.5f && view.m_config.boxHeight == 22 && view.m_config.ActiveWorkView == activeWork, "shortcuts preserve zoom and view mode");
	}
	Check(SetKeyboardState(saved) != 0, "restore test thread keyboard state");
	view.WinProc(nullptr, WM_KEYDOWN, VK_F1, 1);
	Check(view.m_helpVisible && view.m_selectionPinned && !view.m_processSelected, "F1 opens pinned Help even while another tooltip is open");
	view.WinProc(nullptr, WM_CHAR, 'X', 1); view.WinProc(nullptr, WM_KEYDOWN, VK_SPACE, 1);
	Check(view.m_filterString.empty() && !view.m_paused, "Help consumes typing and playback keys instead of changing the background");
	view.WinProc(nullptr, WM_KEYDOWN, VK_ESCAPE, 1);
	Check(!view.m_helpVisible && !view.m_selectionPinned, "Esc closes Help");
	for (UINT message : {WM_NCLBUTTONDOWN, WM_NCRBUTTONDOWN, WM_NCMBUTTONDOWN, WM_NCLBUTTONDBLCLK})
	{
		view.m_selectionPinned = true; view.m_errorsSelected = true;
		view.m_helpVisible = true; view.m_processSelected = true;
		view.m_buildStatsVisible = true;
		view.m_tooltipScroll = 120; view.m_contextMenuOpen = true;
		view.WinProc(nullptr, message, HTCAPTION, 0);
		Check(!view.m_selectionPinned && !view.m_errorsSelected && !view.m_helpVisible && !view.m_processSelected && !view.m_contextMenuOpen && !view.m_tooltipScroll,
			"native title-bar clicks close every pinned card and context menu");
		Check(!view.m_tooltipInteractionReport, "title-bar dismissal clears text-selection interaction");
		Check(!view.m_buildStatsVisible, "title-bar dismissal also closes the statistics snapshot");
	}
	view.m_selectionPinned = false; view.ClearTooltipInteraction();
	for (WPARAM c : {1u, 3u, 8u, 9u, 13u, 27u})
	{
		int redraws = view.redraws; view.WinProc(nullptr, WM_CHAR, c, 1);
		Check(view.redraws == redraws && view.m_filterString.empty(), "non-printable characters are inert outside pinned tooltips too");
	}
	int redraws = view.redraws; view.WinProc(nullptr, WM_CHAR, 'F', 1);
	Check(view.m_filterString == TC("F") && view.redraws == redraws + 1, "normal text still updates the process filter");
	Check(view.m_scrollPosX == -120 && view.m_scrollPosY == -300 && !view.scrollbarUpdates, "printable text cannot fall through into scrolling either");
	view.m_traceView.finished = false;
	view.WinProc(nullptr, WM_KEYDOWN, VK_SPACE, 1); view.WinProc(nullptr, WM_CHAR, ' ', 1);
	Check(view.m_filterString == TC("F ") && !view.m_paused, "Space adds a filter separator without pausing");
	view.WinProc(nullptr, WM_CHAR, 'c', 1); view.WinProc(nullptr, WM_CHAR, 'p', 1); view.WinProc(nullptr, WM_CHAR, 'p', 1);
	Check(view.m_filterString == TC("F cpp"), "typing continues after the separator");
	view.WinProc(nullptr, WM_KEYDOWN, VK_BACK, 1); view.WinProc(nullptr, WM_CHAR, 8, 1);
	Check(view.m_filterString == TC("F cp"), "Backspace edits multi-term filters once");
	view.WinProc(nullptr, WM_KEYDOWN, VK_ESCAPE, 1); view.WinProc(nullptr, WM_CHAR, 27, 1);
	Check(view.m_filterString.empty(), "Esc clears the entire filter");
	view.WinProc(nullptr, WM_KEYDOWN, VK_SPACE, 1); view.WinProc(nullptr, WM_CHAR, ' ', 1);
	Check(view.m_filterString.empty() && view.m_paused, "Space still pauses when no filter is active");
	puts("PASS: actual Ctrl+C/Ctrl+A key+character sequences, repeat, exact clipboard dispatch, zoom/scroll/selection stability, control characters and filtering");
	return 0;
}
