// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include "UbaTrace.h"

static void CheckSeekToLive(bool pinned)
{
	Trace trace(g_nullLogWriter);
	StringBuffer<> name; name.Appendf(TC("SeekLive_%u_%u"), uba::GetCurrentProcessId(), u32(pinned));
	Check(trace.StartWrite(name.data, 4 * 1024 * 1024, name.data), "start isolated live seek trace");
	trace.SessionAdded(0, 0, TCV("Coordinator"), TCV("live-seek-regression-host"));
	trace.StatusUpdate(10, 6, TCV("Live seek regression with a private channel separate from the user's builds"), LogEntryType_Info);
	trace.ProgressUpdate(10, 1, 0);
	trace.ProcessAdded(0, 1, TCV("Example.cpp [Compile]"), {}, TCV("cl.exe"));
	Check(trace.GetPublishedSize() > 128, "publish live header and events");
	TestLogger logger; HeadlessBackend backend; VisualizerConfig config(TC(""));
	Visualizer view(config, logger, backend);
	view.m_activeTraces = {trace.GetNamedTrace()};
	Check(view.RefreshTraceTabs(), "attach live seek trace");
	if (pinned)
	{
		auto* tab = view.FindTraceTab(view.m_currentTraceKey);
		tab->retained = view.m_trace.RetainData(true);
		Check(tab->retained != nullptr, "retain pinned live source");
	}
	Check(view.Seek(0) && view.m_replay && view.m_holdTraceForReplay, "seeking into history keeps replay mode");
	view.SetPlaybackPaused(true, GetTime());
	Check(view.Seek(MsToTime(60 * 60 * 1000)), "seek past live edge while paused");
	Check(!view.m_replay && !view.m_paused && !view.m_holdTraceForReplay && view.m_autoScroll, "seeking past live edge resumes live mode and scrolling");
	Check(view.m_traceView.startTime == view.m_traceView.realStartTime && !view.m_traceView.finished, "live reader restores producer clock");
	trace.ProgressUpdate(10, 2, 0);
	view.UpdateTrace();
	Check(view.m_traceView.progressProcessesDone == 2, "new events continue arriving after live seek");
	trace.ProcessExited(1, 0); trace.StopWrite(nullptr); view.UpdateTrace();
	Check(view.m_traceView.finished, "resumed reader observes producer completion");
	Check(view.Seek(0), "seek into completed recording");
	view.Seek(MsToTime(60 * 60 * 1000));
	Check(view.m_replay != 0, "completed named recording stays in replay when seeking past its end");
}

int wmain(int argc, wchar_t** argv)
{
	CheckSeekToLive(false);
	CheckSeekToLive(true);
	TestLogger logger;
	HeadlessBackend backend;
	VisualizerConfig config(TC(""));
	Visualizer view(config, logger, backend);
	if (argc > 1)
	{
		view.m_fileName.Append(argv[1]);
		Check(view.NewTrace(0, false), "read supplied trace");
		u64 lastStop = 0;
		for (auto& session : view.m_traceView.sessions)
			for (auto& processor : session.processors)
				for (auto& process : processor.processes)
					if (process.stop != ~u64(0)) lastStop = Max(lastStop, process.stop);
		printf("Trace v%u: %u/%u tasks, %u exited processes, last process stop %.3fs, summary=%d\n",
			view.m_traceView.version, view.m_traceView.progressProcessesDone, view.m_traceView.progressProcessesTotal,
			view.m_traceView.totalProcessExitedCount, double(TimeToS(lastStop)), view.m_traceView.endMarkerSeen);
		Check(view.Seek(0), "rewind saved trace before pausing");
		view.SetPlaybackPaused(true, GetTime());
		view.Seek(lastStop + MsToTime(60 * 60 * 1000));
		Check(view.m_replay && view.m_paused, "seeking beyond a saved file preserves paused replay");
		view.m_fileName.Clear();
		view.Reset();
		view.m_paused = false;
	}

	const u64 second = MsToTime(1000);
	const u64 wall = GetTime();
	view.m_usingNamed = true;
	view.m_traceView.finished = false;
	view.m_traceView.realStartTime = wall - 240 * second;
	view.m_traceView.startTime = view.m_traceView.realStartTime;
	view.m_replay = 0;
	Check(view.GetPlayTime(wall) == 240 * second, "live trace starts at recording time");
	view.SetReplaySpeed(2, wall);
	printf("At recording time 300s, 2x live replay draws active bars to %.3fs\n", double(TimeToS(view.GetPlayTime(wall + 60 * second))));
	Check(view.GetPlayTime(wall + 60 * second) == 300 * second, "accelerated replay cannot draw active bars into the future");
	Check(view.GetPlayTime(wall + 120 * second) == 360 * second, "caught-up replay advances at recording speed");

	view.SetReplayPosition(100 * second, wall);
	Check(view.GetPlayTime(wall + 10 * second) == 120 * second, "replay behind live edge retains chosen speed");
	Check(view.GetPlayTime(wall + 140 * second) == 380 * second, "replay catches live edge continuously");
	Check(view.GetPlayTime(wall + 150 * second) == 390 * second, "replay stays at live edge after catching up");
	view.SetPlaybackPaused(true, wall + 150 * second);
	Check(view.GetPlayTime(wall + 200 * second) == 390 * second, "pause at live edge freezes capped position");
	view.SetPlaybackPaused(false, wall + 200 * second);
	Check(view.GetPlayTime(wall + 210 * second) == 410 * second, "resume behind live edge retains acceleration");
	view.SetReplaySpeed(1, wall + 210 * second);
	Check(view.GetPlayTime(wall + 220 * second) == 420 * second, "slowdown after catch-up is continuous");

	view.m_usingNamed = false;
	view.m_fileName.Append(TC("saved.uba"));
	view.SetReplaySpeed(4, wall);
	view.SetReplayPosition(240 * second, wall);
	Check(view.GetPlayTime(wall + 60 * second) == 480 * second, "saved-file replay remains unrestricted");
	puts("PASS: live-edge seek, pinned live seek, continued events/completion, finished/file replay, catch-up, pause/resume, speed changes");
	return 0;
}
