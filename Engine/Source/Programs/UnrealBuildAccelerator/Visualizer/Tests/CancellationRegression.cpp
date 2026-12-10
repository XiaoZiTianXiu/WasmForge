// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain

int wmain()
{
	TestLogger logger; HeadlessBackend backend; VisualizerConfig config(TC(""));
	Visualizer view(config, logger, backend);
	auto& trace = view.m_traceView;
	auto& reader = view.m_trace;
	auto reset = [&]()
	{
		reader.Reset(trace);
		Check(!trace.processCancellationObserved && !trace.processCancellationCount && !trace.endMarkerSeen && !trace.unfinishedProcessesAtEnd, "new trace/seek clears termination evidence");
		trace.version = TraceVersion; trace.frequency = GetFrequency(); trace.timeMultiplier = 1;
		trace.finished = false; trace.progressProcessesTotal = 20; trace.progressProcessesDone = 10;
		trace.sessions.emplace_back(); reader.m_sessionIndexToSession.push_back(0);
	};
	auto begin = [&]() { return reader.ProcessBegin(trace, 0, 123, 0, TC("Module.Core.cpp"), {}, TraceView::ProcessType_Normal, TC("cl.exe")); };
	auto cancelProcess = [&]()
	{
		u8 data[4096]; BinaryWriter writer(data, 0, sizeof(data));
		writer.WriteByte(TraceType_ProcessExited); writer.Write7BitEncoded(MsToTime(1000)); writer.WriteU32(123); writer.WriteU32(ProcessCancelExitCode);
		ProcessStats ps; SessionStats ss; StorageStats storage; KernelStats kernel;
		ps.Write(writer); ss.Write(writer); storage.Write(writer); kernel.Write(writer); writer.WriteByte(255);
		BinaryReader event(data, 0, writer.GetPosition());
		Check(reader.ReadTrace(trace, event, ~u64(0)), "read recorded cancellation exit");
	};
	auto endTrace = [&]()
	{
		u8 data[32]; BinaryWriter writer(data, 0, sizeof(data));
		writer.WriteByte(TraceType_Summary); writer.Write7BitEncoded(MsToTime(2000));
		BinaryReader event(data, 0, writer.GetPosition());
		Check(reader.ReadTrace(trace, event, MsToTime(1000)) && !trace.endMarkerSeen, "replay does not see a future cancellation/end");
		Check(!reader.ReadTrace(trace, event, MsToTime(2000)) && trace.endMarkerSeen && trace.finished, "terminal record closes the trace");
	};
	reset(); begin(); cancelProcess();
	Check(trace.processCancellationObserved && trace.processCancellationCount == 1, "actual cancellation event and count are retained");
	Check(view.GetPanelWatermarkText().Equals(TC("In Progress")), "one cancelled task does not cancel a running build");
	view.m_paused = true; Check(view.GetPanelWatermarkText().Equals(TC("Paused")), "paused replay still takes precedence"); view.m_paused = false;
	trace.finished = true;
	Check(view.GetPanelWatermarkText().Equals(TC("Cancelled")), "recorded cancellation at EOF displays Cancelled");
	trace.failedProcesses.push_back({0, 0, 0}); trace.progressErrorCount = 1;
	Check(view.GetPanelWatermarkText().Equals(TC("Error")), "build errors take precedence over cancellation cleanup");
	trace.failedProcesses.clear(); trace.processCancellationCount = 76; trace.progressErrorCount = 76; trace.progressProcessesDone = 20;
	Check(view.GetVisibleErrorCount() == 0 && view.GetPanelWatermarkText().Equals(TC("Cancelled")), "Ctrl-C cleanup errors are hidden even when cancelled work advances done to total");
	trace.progressProcessesDoneBeforeFirstError = 7;
	Check(view.GetVisibleProgressDone() == 7, "cancelled build preserves the last progress count from before synthetic completion");
	view.m_firstErrorObserved = true; view.m_errorsSelected = true; view.m_selectionPinned = true;
	Check(view.AutoShowFirstError() && !view.m_errorsSelected && !view.m_selectionPinned && !view.m_firstErrorObserved, "Ctrl-C cleanup does not leave an empty error popup pinned");
	trace.failedProcesses.push_back({0, 0, 0}); trace.progressErrorCount = 77;
	Check(view.GetVisibleErrorCount() == 1 && view.GetPanelWatermarkText().Equals(TC("Error")), "real failures remain visible when followed by bulk cancellation");
	trace.failedProcesses.clear();
	trace.progressErrorCount = 0;
	Check(view.GetVisibleProgressDone() == 20, "ordinary completed progress is not replaced by cancellation history");
	Check(view.GetPanelWatermarkText().Equals(TC("Success")), "completed retry build is not Cancelled");
	reset(); trace.progressProcessesDone = 11; trace.progressErrorCount = 4;
	Check(!view.AutoShowFirstError() && !view.m_errorsSelected && !view.m_firstErrorObserved, "aggregate errors wait for process detail instead of flashing an empty popup");
	for (bool racing : {false, true})
	{
		reset(); auto process = begin();
		if (racing) process->isRacing = true; else process->killReason = TC("mem");
		cancelProcess(); Check(!trace.processCancellationObserved, "racing/memory-retry exits are not build cancellation evidence");
	}
	reset(); begin(); endTrace();
	Check(trace.unfinishedProcessesAtEnd && reader.m_activeProcesses.empty(), "terminal cleanup preserves evidence of outstanding work");
	Check(view.GetPanelWatermarkText().Equals(TC("Cancelled")), "recorded early end with unfinished work is Cancelled");
	reset(); endTrace();
	Check(view.GetPanelWatermarkText().Equals(TC("Cancelled")), "early end with queued work but no running processes is Cancelled");
	reset(); begin(); reader.StopAllActive(trace, MsToTime(2000));
	Check(!trace.endMarkerSeen && view.GetPanelWatermarkText().Equals(TC("Incomplete")), "host loss without an end record is not called cancellation");
	reset(); begin(); trace.finished = true;
	Check(view.GetPanelWatermarkText().Equals(TC("Incomplete")), "abrupt EOF with running work remains Incomplete");
	reset(); trace.progressProcessesDone = 20; endTrace();
	Check(view.GetPanelWatermarkText().Equals(TC("Success")), "normal completed end remains Success");
	puts("PASS: recorded cancellation, early end, queued work, replay/reset, errors/retries/races, unknown termination and success");
	return 0;
}
