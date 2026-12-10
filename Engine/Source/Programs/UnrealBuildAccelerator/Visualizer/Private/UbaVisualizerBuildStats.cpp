// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"

namespace uba
{
	void Visualizer::ShowBuildStats()
	{
		if (m_traceView.sessions.empty()) return;
		u64 time = GetPlayTime();
		CloseContextMenu(false);
		Unselect();
		BuildStatsReport(m_buildStatsReport, time);
		m_buildStatsVisible = true;
		m_selectionPinned = true;
		m_tooltipScroll = 0;
		m_tooltipScrollRemainder = m_tooltipZoomRemainder = 0;
		m_tooltipAnchor = {Max(8, m_clientWidth / 2 - 350), GetSummaryHeight()};
		Redraw(false);
	}

	void Visualizer::BuildStatsReport(TooltipReport& report, u64 playTime)
	{
		report = {};
		report.diagnosticLayout = true;
		report.wrapAtWords = true;
		report.maxWidth = 760;
		report.Add(TooltipReport::Title, TCV("Build statistics"));
		report.Add(TooltipReport::Note, TCV("Snapshot of this trace. Right-click to copy all statistics or refresh the snapshot."));
		StringBuffer<> text;
		auto pair = [&](StringView label, StringView value) { report.Add(TooltipReport::Pair, label, value); };
		auto number = [&](StringView label, u64 value) { pair(label, text.Clear().AppendValue(value)); };
		auto duration = [&](StringView label, u64 value) { pair(label, ToView(TimeToText(value, true).str)); };
		if (!m_fileName.IsEmpty()) pair(TCV("Trace"), m_fileName);
		else if (!m_namedTrace.IsEmpty()) pair(TCV("Trace"), m_namedTrace);
		pair(TCV("State"), m_traceView.finished ? TCV("Finished trace") : m_paused ? TCV("Paused snapshot") : m_replay ? TCV("Replay snapshot") : TCV("Build in progress"));
		if (m_traceView.progressProcessesTotal)
			pair(TCV("Build tasks"), text.Clear().Appendf(TC("%u / %u done"), m_traceView.progressProcessesDone, m_traceView.progressProcessesTotal));
		number(TCV("Build errors"), GetVisibleErrorCount());

		struct Result { const TraceView::Process* process = nullptr; u32 session = 0; u64 value = 0; };
		Result longest, local, remote, memory, cpu;
		u64 work[2]{}, completedWork = 0, cpuTime = 0, lastProcessEnd = 0;
		u32 attempts[2]{}, active[2]{}, succeeded = 0, failed = 0, cancelled = 0, unknown = 0, completed = 0;
		u32 memorySamples = 0, cpuSamples = 0, helpersUsed = 0, races = 0;
		auto retain = [&](Result& best, const TraceView::Process& process, u32 session, u64 value) {
			if (!best.process || value > best.value) best = {&process, session, value};
		};
		auto outcome = [&](const TraceView::Process& process) -> StringView {
			if (process.stop == ~u64(0)) return m_traceView.finished ? TCV("No exit recorded") : TCV("Running (so far)");
			if (!process.returnedReason.empty() || process.killReason || process.exitCode == ProcessCancelExitCode) return TCV("Cancelled / returned");
			if (process.exitCode == ~0u && process.stats.empty() && process.logLines.empty()) return TCV("Unknown outcome");
			return process.exitCode ? TCV("Failed") : TCV("Succeeded");
		};
		for (u32 si = 0; si < m_traceView.sessions.size(); ++si)
		{
			bool used = false;
			for (auto& processor : m_traceView.sessions[si].processors)
				for (auto& process : processor.processes)
				{
					if (process.stop != ~u64(0)) lastProcessEnd = Max(lastProcessEnd, process.stop);
					if (process.isIdle || process.type != TraceView::ProcessType_Normal) continue;
					used = true;
					u32 side = si != 0;
					++attempts[side];
					races += process.isRacing;
					bool running = process.stop == ~u64(0);
					if (running && m_traceView.finished) { ++unknown; continue; }
					u64 end = running ? playTime : process.stop;
					u64 elapsed = end > process.start ? end - process.start : 0;
					work[side] += elapsed;
					if (running) ++active[side];
					else
					{
						++completed; completedWork += elapsed;
						StringView state = outcome(process);
						if (state.Equals(TCV("Cancelled / returned"))) ++cancelled;
						else if (state.Equals(TCV("Unknown outcome"))) ++unknown;
						else if (process.exitCode) ++failed;
						else ++succeeded;
					}
					retain(longest, process, si, elapsed);
					retain(side ? remote : local, process, si, elapsed);
					if (running || process.stats.empty()) continue;
					BinaryReader reader(process.stats.data(), 0, process.stats.size());
					ProcessStats stats; stats.Read(reader, m_traceView.version);
					// Use the same peak as UBA's process memory accounting, including the
					// job's subprocesses when Windows supplies job-object statistics.
					u64 peak = stats.peakJobMemory ? stats.peakJobMemory.load() : stats.peakMemory.load();
					if (peak) { ++memorySamples; retain(memory, process, si, peak); }
					if (stats.cpuTime && m_traceView.frequency)
					{
						++cpuSamples;
						u64 time = u64(double(stats.cpuTime.load()) * double(GetFrequency()) / double(m_traceView.frequency));
						cpuTime += time;
						retain(cpu, process, si, time);
					}
				}
			if (si && used) ++helpersUsed;
		}
		duration(m_traceView.finished ? TCV("Last recorded process end") : TCV("Elapsed at snapshot"), m_traceView.finished ? lastProcessEnd : playTime);

		auto highlight = [&](StringView title, const Result& result, bool bytes = false) {
			report.Add(TooltipReport::Section, title);
			if (!result.process) { report.Add(TooltipReport::Note, TCV("No recorded data yet.")); return; }
			if (bytes) pair(TCV("Peak memory"), ToView(BytesToText(result.value).str));
			else duration(TCV("Duration"), result.value);
			report.Add(TooltipReport::Text, result.process->description);
			pair(TCV("Host"), text.Clear().Appendf(TC("%s (%s)"), m_traceView.sessions[result.session].name.c_str(), result.session ? TC("remote") : TC("local")));
			pair(TCV("Process"), text.Clear().Appendf(TC("%u - %s%s"), result.process->id, outcome(*result.process).data, result.process->isRacing ? TC(" - racing") : TC("")));
		};
		highlight(TCV("Longest process - overall"), longest);
		highlight(TCV("Longest process - local"), local);
		highlight(TCV("Longest process - remote"), remote);
		highlight(TCV("Process using most memory"), memory, true);
		highlight(TCV("Most CPU time"), cpu);

		report.Add(TooltipReport::Section, TCV("Process totals"));
		number(TCV("Process attempts"), attempts[0] + attempts[1]);
		pair(TCV("Local / remote attempts"), text.Clear().Appendf(TC("%u / %u"), attempts[0], attempts[1]));
		pair(TCV("Running local / remote"), text.Clear().Appendf(TC("%u / %u"), active[0], active[1]));
		pair(TCV("Succeeded / failed"), text.Clear().Appendf(TC("%u / %u"), succeeded, failed));
		pair(TCV("Cancelled or returned / unknown"), text.Clear().Appendf(TC("%u / %u"), cancelled, unknown));
		number(TCV("Attempts marked racing"), races);
		number(TCV("Remote helpers used"), helpersUsed);
		report.Add(TooltipReport::Note, TCV("Attempts include retries and racing copies. Idle slots, cache lookups/downloads and task markers are excluded."));

		report.Add(TooltipReport::Section, TCV("Time and resource totals"));
		duration(TCV("Combined process time"), work[0] + work[1]);
		duration(TCV("Local process time"), work[0]);
		duration(TCV("Remote process time"), work[1]);
		if (completed) duration(TCV("Average completed attempt"), completedWork / completed);
		else pair(TCV("Average completed attempt"), TCV("No completed processes yet"));
		if (cpuSamples) duration(TCV("Recorded CPU time"), cpuTime);
		else pair(TCV("Recorded CPU time"), TCV("Unavailable"));
		pair(TCV("Memory / CPU samples"), text.Clear().Appendf(TC("%u / %u completed attempts"), memorySamples, cpuSamples));
		report.Add(TooltipReport::Note, TCV("Process time is the sum of attempt durations, including running time so far; parallel work overlaps. CPU and peak memory are recorded on exit. Missing samples are not zero usage. Memory can include subprocesses (Windows job peak when available)."));
		if (!m_traceView.sessions.empty())
		{
			auto& host = m_traceView.sessions[0];
			auto peakUsed = [](const Vector<u64>& availableSamples, u64 total, u64& outUsed)
				{
					bool sampled = false;
					for (u64 available : availableSamples)
						if (total && available <= total) { outUsed = Max(outUsed, total - available); sampled = true; }
					return sampled;
				};
			u64 committedUsed = 0;
			u64 physicalUsed = 0;
			bool committedSampled = peakUsed(host.memAvail, host.memTotal, committedUsed);
			bool physicalSampled = peakUsed(host.memPhysicalAvail, host.memPhysicalTotal, physicalUsed);
			if (committedSampled)
				pair(TCV("Peak local machine committed (sampled)"), ToView(BytesToText(committedUsed, true).str));
			if (physicalSampled)
				pair(TCV("Peak local machine physical (sampled)"), ToView(BytesToText(physicalUsed, true).str));
			if (host.memPageFileTotal)
			{
				u64 pageFileUsed = 0;
				for (u64 inUse : host.memPageFileInUse)
					pageFileUsed = Max(pageFileUsed, inUse);
				pair(TCV("Peak local machine page file (sampled)"), ToView(BytesToText(pageFileUsed, true).str));
			}
			if (committedSampled || physicalSampled || host.memPageFileTotal)
				report.Add(TooltipReport::Note, TCV("Machine memory includes other applications, not just this build."));
		}
	}
}
