// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Linked against the actual Visualizer objects; no window, sleeps or services.
#include "UbaVisualizer.h"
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

struct HeadlessBackend : VisualizerBackend
{
	const tchar* GetName() override { return TC("Headless"); }
	void Init(void*) override {}
	void Reset() override {}
	void Resize(int, int) override {}
	void Paint(const Function<void(PaintContext&, RECT)>&) override {}
	PaintContext* CreateContext(int, int) override { return nullptr; }
	void DeleteContext(PaintContext*) override {}
	BrushHandle CreateSolidBrush(COLORREF) override { return nullptr; }
	PenHandle CreatePen(COLORREF) override { return nullptr; }
	FontHandle CreateFont(const tchar*, int, bool) override { return nullptr; }
	void DeleteFont(FontHandle) override {}
};

static void Check(bool ok, const char* message)
{
	if (ok) return;
	fprintf(stderr, "FAIL: %s\n", message);
	exit(1);
}

int wmain(int argc, wchar_t** argv)
{
	Check(argc >= 2, "pass the generated 40-second fixture");
	TestLogger logger;
	HeadlessBackend backend;
	VisualizerConfig config(TC(""));
	Visualizer view(config, logger, backend);
	view.m_fileName.Append(argv[1]);
	if (argc == 3 && TCV("--dump-status").Equals(argv[2]))
	{
		Check(view.NewTrace(0, false), "read status trace");
		for (auto& item : view.m_traceView.statusMap)
			wprintf(L"row %u col %u: %s\n", u32(item.first >> 32), u32(item.first), item.second.text.c_str());
		return 0;
	}
	Check(view.NewTrace(1, false), "open replay");
	Check(view.m_holdTraceForReplay, "listener must not switch sources during manual replay");
	const u64 second = MsToTime(1000);
	const u64 wall = GetTime();
	view.SetReplayPosition(10 * second, wall);
	Check(view.GetPlayTime(wall + second) == 11 * second, "1x advances normally");
	view.SetReplaySpeed(4, wall + second);
	Check(view.GetPlayTime(wall + second) == 11 * second, "speed-up does not jump forward");
	Check(view.GetPlayTime(wall + 2 * second) == 15 * second, "4x applies only to future time");
	view.SetPlaybackPaused(true, wall + 2 * second);
	Check(view.GetPlayTime(wall + 100 * second) == 15 * second, "pause freezes time");
	view.SetReplaySpeed(2, wall + 100 * second);
	Check(view.GetPlayTime(wall + 110 * second) == 15 * second, "speed change while paused stays fixed");
	view.SetPlaybackPaused(false, wall + 110 * second);
	Check(view.m_replay == 2, "resume retains chosen speed");
	Check(view.GetPlayTime(wall + 111 * second) == 17 * second, "resume excludes paused wall time");
	view.SetReplaySpeed(0, wall + 111 * second);
	Check(view.m_replay == 1, "slowing down cannot enter unbounded live mode");
	Check(view.GetPlayTime(wall + 112 * second) == 18 * second, "slowdown is continuous");
	Check(view.GetPlayTime(wall) == 17 * second, "earlier wall sample cannot unsigned-underflow");

	Check(view.NewTrace(4, true), "start a paused accelerated replay");
	Check(view.Seek(25 * second), "seek while paused");
	Check(view.GetPlayTime() == 25 * second && view.m_replay == 4, "paused seek has exact time and retains speed");
	Check(!view.m_traceView.finished && view.m_traceView.progressProcessesDone < view.m_traceView.progressProcessesTotal, "seek does not consume future events");
	u32 laterDone = view.m_traceView.progressProcessesDone;
	Check(view.Seek(5 * second), "seek backwards while paused");
	Check(view.GetPlayTime() == 5 * second && view.m_traceView.progressProcessesDone < laterDone, "backwards seek resets reader and clock");
	view.SetPlaybackPaused(false);
	view.UpdateTrace();
	Check(!view.m_traceView.finished && view.GetPlayTime() < 6 * second, "resume after seek does not jump to end");

	Check(view.NewTrace(1, false), "restart for full incremental playback");
	u32 previous = 0;
	for (u32 frame = 0; frame < 2400; ++frame)
	{
		u64 position = u64(frame) * second / 60;
		view.SetReplayPosition(position);
		view.UpdateTrace();
		Check(!view.m_traceView.finished || position >= MsToTime(39900), "60 Hz playback must not finish before the last fixture event at 39.9s");
		Check(view.m_traceView.progressProcessesDone >= previous, "progress stays monotonic");
		previous = view.m_traceView.progressProcessesDone;
		for (auto& session : view.m_traceView.sessions)
			for (auto& processor : session.processors)
				for (auto& process : processor.processes)
					Check(process.stop == ~u64(0) || process.stop <= position + MsToTime(100), "no future process completions consumed");
	}
	view.SetReplayPosition(41 * second);
	view.UpdateTrace();
	Check(view.m_traceView.finished, "playback eventually finishes");
	Check(view.m_traceView.progressProcessesDone == view.m_traceView.progressProcessesTotal, "all tasks finish");
	view.SetPlaybackPaused(true);
	Check(!view.m_paused && view.m_traceView.finished, "pause on a completed file cannot reopen exhausted reader");

	// A live trace uses its recording start, not the time the visualizer opened.
	view.m_fileName.Clear();
	view.m_traceView.finished = false;
	view.m_traceView.startTime = wall - 20 * second;
	view.m_replay = 0;
	view.SetPlaybackPaused(true, wall);
	Check(view.GetPlayTime(wall + 5 * second) == 20 * second, "live pause captures trace-relative position");
	view.SetPlaybackPaused(false, wall + 5 * second);
	Check(view.GetPlayTime(wall + 6 * second) == 21 * second, "live resume uses same time base as rendering");

	view.m_summaryFont.height = 18;
	view.m_clientWidth = 1500;
	view.m_config.showStatus = false;
	view.m_config.showTimeline = false;
	int headerHeight = view.GetSummaryHeight();
	view.m_config.showTimeline = true;
	Check(view.GetSummaryHeight() == headerHeight, "timeline layer does not reserve a top ruler");
	Check(view.NewTrace(0, false), "return to live mode");
	Check(!view.m_holdTraceForReplay, "explicit return to live releases listener hold");
	puts("PASS: continuous speed/pause/seek/live clocks, 2400 incremental reader frames, EOF, bottom-only ruler");
	return 0;
}
