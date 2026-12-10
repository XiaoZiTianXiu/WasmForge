// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizerReport.h"
#include "UbaVisualizer.h"
#include "UbaSessionInfo.h"

namespace uba
{
	void TooltipReport::Add(Kind kind, StringView label, StringView value, StringView time, StringView bytes, COLORREF marker)
	{
		layoutWidth = 0;
		rows.push_back({kind, TString(label.data, label.count), TString(value.data, value.count), TString(time.data, time.count), TString(bytes.data, bytes.count), marker});
	}
	static TString MetricName(StringView name)
	{
		// Match the original stats printer: capitalize the first letter only.
		// CreateFile, GetFileInfo and other identifiers must stay searchable verbatim.
		TString text(name.data, name.count);
		if (!text.empty()) text[0] = ToUpper(text[0]);
		return text;
	}
	void TooltipReport::AddTimer(StringView name, const Timer& timer, u64 frequency)
	{
		if (!timer.count) return;
		StringBuffer<> count; count.AppendValue(timer.count.load());
		Add(Stat, MetricName(name), count, ToView(TimeToText(timer.time, false, frequency).str));
	}
	void TooltipReport::AddTimer(StringView name, const TimeAndBytes& timer, u64 frequency)
	{
		if (!timer.count && !timer.bytes) return;
		StringBuffer<> count; count.AppendValue(timer.count.load());
		Add(Stat, MetricName(name), count, ToView(TimeToText(timer.time, false, frequency).str), ToView(BytesToText(timer.bytes).str));
	}
	void TooltipReport::AddTimer(StringView name, const AtomicU64& bytes, u64)
	{
		if (bytes) Add(Stat, MetricName(name), {}, {}, ToView(BytesToText(bytes).str));
	}
	void TooltipReport::AddStats(ProcessStats& s, u64 frequency)
	{
		Add(Section, TCV("Process resources"));
		auto time = [&](StringView label, u64 value) { Add(Stat, label, {}, ToView(TimeToText(value, false, frequency).str)); rows.back().mutedLabel = true; };
		auto memory = [&](StringView label, u64 value) { if (value) { Add(Stat, label, {}, {}, ToView(BytesToText(value).str)); rows.back().mutedLabel = true; } };
		time(TCV("CPU time"), s.cpuTime); time(TCV("Wall time"), s.wallTime);
		memory(TCV("Peak memory"), s.peakMemory); memory(TCV("Peak process memory (Windows)"), s.peakProcessMemory);
		memory(TCV("Peak job memory (Windows)"), s.peakJobMemory);
		for (auto pair : {std::pair<const tchar*, u64>{TC("Read operations"), s.iopsRead}, {TC("Write operations"), s.iopsWrite}, {TC("Other I/O operations"), s.iopsOther}})
			if (pair.second) { StringBuffer<> n; n.AppendValue(pair.second); Add(Stat, ToView(pair.first), n); rows.back().mutedLabel = true; }
		if (!s.hostTotalTime) return;
		Add(Section, TCV("Detours"));
		Timer total(s.GetTotalTime(), s.GetTotalCount()); AddTimer(TCV("Total"), total, frequency);
		AddTimer(TCV("WaitOnResponse"), s.waitOnResponse, frequency);
		Add(Stat, TCV("Host"), {}, ToView(TimeToText(s.hostTotalTime, false, frequency).str));
		Add(Spacer, {}); // Totals/wait/host are not individual detoured operations.
		#define UBA_PROCESS_STAT(var, ver) AddTimer(TCV(#var), s.var, frequency);
		UBA_PROCESS_STATS
		#undef UBA_PROCESS_STAT
		Add(Spacer, {}); // Separate process lifecycle/memory from operation timings.
		time(TCV("Startup time"), s.startupTime); time(TCV("Exit time"), s.exitTime);
		memory(TCV("Detours memory"), s.detoursMemory);
	}
	void TooltipReport::AddStats(SessionStats& s, u64 frequency)
	{
		if (s.IsEmpty()) return;
		Add(Section, TCV("Session"));
		#define UBA_SESSION_STAT(type, var, ver) AddTimer(TCV(#var), s.var, frequency);
		UBA_SESSION_STATS
		#undef UBA_SESSION_STAT
	}
	void TooltipReport::AddStats(StorageStats& s, u64 frequency)
	{
		if (s.IsEmpty()) return;
		Add(Section, TCV("Storage"));
		#define UBA_STORAGE_STAT(type, var, ver) AddTimer(TCV(#var), s.var, frequency);
		UBA_STORAGE_STATS
		#undef UBA_STORAGE_STAT
	}
	void TooltipReport::AddStats(KernelStats& s, u64 frequency)
	{
		if (s.IsEmpty()) return;
		Add(Section, TCV("Kernel"));
		#define UBA_KERNEL_STAT(type, var, ver) AddTimer(TCV(#var), s.var, frequency);
		UBA_KERNEL_STATS
		#undef UBA_KERNEL_STAT
	}
	void TooltipReport::AddStats(CacheFetchStats& s, u64 frequency)
	{
		if (s.IsEmpty()) return;
		Add(Section, TCV("Cache lookup"));
		#define UBA_CACHE_STAT(type, var, ver) AddTimer(TCV(#var), s.var, frequency);
		UBA_CACHE_FETCH_STATS
		#undef UBA_CACHE_STAT
	}
	void TooltipReport::AddStats(CacheSendStats& s, u64 frequency)
	{
		if (s.IsEmpty()) return;
		#define UBA_CACHE_STAT(type, var, ver) AddTimer(TCV(#var), s.var, frequency);
		UBA_CACHE_SEND_STATS
		#undef UBA_CACHE_STAT
	}

	void TooltipReport::AddSummary(const SessionSummary& summary)
	{
		for (auto& row : summary.rows)
		{
			if (row.kind == SessionSummary::Kind::Gap)
			{
				if (!rows.empty() && rows.back().kind != Spacer && rows.back().kind != Section) Add(Spacer, {});
				continue;
			}
			if (row.kind == SessionSummary::Kind::Section)
			{
				if (!rows.empty() && rows.back().kind == Spacer) rows.pop_back();
				Add(Section, row.name);
			}
			else if (row.kind == SessionSummary::Kind::Text) Add(Text, row.name);
			else
			{
				bool standard = true;
				for (auto& value : row.values) standard &= value.name == TC("count") || value.name == TC("time") || value.name == TC("bytes");
				if (standard)
				{
					TString count, time, bytes;
					for (auto& value : row.values)
						(value.name == TC("count") ? count : value.name == TC("time") ? time : bytes) = FormatSummaryValue(value);
					Add(Stat, row.name, count, time, bytes);
				}
				else
				{
					// Paired fields are not count/time columns. Their names retain semantics
					// even for future structured values with no legacy label or log text.
					StringBuffer<> values;
					for (auto& value : row.values)
					{
						if (values.count) values.Append(TCV(" / "));
						values.Append(FormatSummaryValue(value)).Append(' ').Append(value.name);
					}
					Add(Pair, row.name, values);
				}
			}
			rows.back().indent = row.indent;
		}
		while (!rows.empty() && rows.back().kind == Spacer) rows.pop_back();
	}

	void Visualizer::BuildSessionTooltip(TooltipReport& report, u32 sessionIndex)
	{
		report = {};
		const auto& session = m_traceView.sessions[sessionIndex];
		report.Add(TooltipReport::Title, session.name);
		StringBuffer<> info;
		Vector<SessionInfoField> fields;
		for (auto& item : session.infos)
		{
			ParseSessionInfo(item.text, fields);
		}
		for (auto& field : fields) report.Add(TooltipReport::Pair, field.name, field.value);
		if (session.summaryData.rows.empty())
			report.Add(TooltipReport::Text, m_traceView.finished || session.disconnectTime != ~u64(0) ? TCV("Session summary was not received") : TCV("Session summary is available when the session finishes"));
		else report.AddSummary(session.summaryData);
		if (sessionIndex == 0)
			for (auto& summary : m_traceView.cacheSummaries) report.AddSummary(summary.data);
		for (auto& pair : session.drives)
		{
			auto& d = pair.second;
			report.Add(TooltipReport::Section, info.Clear().Appendf(TC("Drive %c"), pair.first));
			report.Add(TooltipReport::Stat, TCV("Read"), info.Clear().AppendValue(d.totalReadCount), {}, ToView(BytesToText(d.totalReadBytes).str));
			report.Add(TooltipReport::Stat, TCV("Write"), info.Clear().AppendValue(d.totalWriteCount), {}, ToView(BytesToText(d.totalWriteBytes).str));
		}
	}

	void Visualizer::PaintSessionTooltip(PaintContext& context)
	{
		if (m_sessionSelectedIndex >= m_traceView.sessions.size()) return;
		// Keep the selected text stable while the trace continues to arrive. Once
		// selection is cleared, the usual revision checks catch up immediately.
		if (m_sessionReportIndex == m_sessionSelectedIndex && IsTooltipSelectionHeld(m_sessionReport)) { PaintTooltipReport(context, m_sessionReport); return; }
		auto& session = m_traceView.sessions[m_sessionSelectedIndex];
		size_t cacheCount = m_sessionSelectedIndex == 0 ? m_traceView.cacheSummaries.size() : 0;
		if (m_sessionReport.rows.empty() || m_sessionReportIndex != m_sessionSelectedIndex || m_sessionReportRevision != session.summaryData.revision || m_sessionReportInfoCount != session.infos.size() || m_sessionReportCacheCount != cacheCount || m_sessionReportUpdateCount != session.updates.size() || m_sessionReportDisconnect != session.disconnectTime || m_sessionReportFinished != m_traceView.finished)
		{
			BuildSessionTooltip(m_sessionReport, m_sessionSelectedIndex);
			m_sessionReportIndex = m_sessionSelectedIndex; m_sessionReportRevision = session.summaryData.revision;
			m_sessionReportInfoCount = session.infos.size(); m_sessionReportCacheCount = cacheCount;
			m_sessionReportUpdateCount = session.updates.size(); m_sessionReportDisconnect = session.disconnectTime;
			m_sessionReportFinished = m_traceView.finished;
		}
		PaintTooltipReport(context, m_sessionReport);
	}

	void Visualizer::BuildProcessTooltip(TooltipReport& report, const TraceView::Process& process)
	{
		report = {};
		report.Add(TooltipReport::Title, process.isIdle ? TCV("Waiting for process") : ToView(process.description));
		auto pair = [&](StringView key, StringView value) { report.Add(TooltipReport::Pair, key, value); };
		StringBuffer<> value;
		if (*process.application) pair(TCV("Binary"), ToView(process.application));
		if (process.type != TraceView::ProcessType_Task)
		{
			pair(TCV("Host"), m_processSelectedLocation.sessionIndex == 0 ? TCV("Local") : ToView(m_traceView.GetSession(m_processSelectedLocation).name));
			pair(TCV("Process ID"), value.Clear().AppendValue(process.id));
		}
		pair(TCV("Started"), value.Clear().Appendf(TC("%s  (%s)"), TimeToText(process.start, true).str, GetWorldTime(process.start).data));
		report.durationRow = int(report.rows.size()); pair(TCV("Duration"), {});
		bool exited = process.stop != ~u64(0);
		pair(TCV("State"), !exited ? TCV("Running") : (process.exitCode ? TCV("Failed / cancelled") : TCV("Finished")));
		report.interactive = true;
		report.detailsExpanded = m_config.ProcessTooltipDetailsExpanded;
		report.Add(TooltipReport::Details, TCV("Details"));
		if (report.detailsExpanded)
		{
		if (!process.returnedReason.empty()) pair(TCV("Returned"), process.returnedReason);
		if (exited && process.exitCode)
		{
			if (process.exitCode == ProcessCancelExitCode) value.Clear().Append(process.isRacing ? TCV("Cancelled (lost race)") : TCV("Cancelled"));
			else if (process.exitCode >= 0xC0000000u) value.Clear().Appendf(TC("0x%X"), process.exitCode);
			else value.Clear().AppendValue(process.exitCode);
			pair(TCV("Exit code"), value);
		}
		if (exited && !process.stats.empty())
		{
			BinaryReader reader(process.stats.data(), 0, process.stats.size());
			ProcessStats ps; SessionStats ss; StorageStats storage; KernelStats kernel; CacheFetchStats cache;
			if (process.type == TraceView::ProcessType_CacheFetchTest || process.type == TraceView::ProcessType_CacheFetchDownload)
			{
				pair(TCV("Cache result"), process.returnedReason.empty() ? TCV("Hit") : TCV("Miss"));
				cache.Read(reader, m_traceView.version);
				if (reader.GetLeft()) { storage.Read(reader, m_traceView.version); kernel.Read(reader, m_traceView.version); }
				report.AddStats(cache, m_traceView.frequency);
			}
			else
			{
				ps.Read(reader, m_traceView.version);
				if (reader.GetLeft())
				{
					if (process.isRemote || (m_traceView.version >= 36 && !process.isReuse)) ss.Read(reader, m_traceView.version);
					storage.Read(reader, m_traceView.version); kernel.Read(reader, m_traceView.version);
				}
				report.AddStats(ps, m_traceView.frequency); report.AddStats(ss, m_traceView.frequency);
			}
			report.AddStats(storage, m_traceView.frequency); report.AddStats(kernel, m_traceView.frequency);
		}
		auto write = m_traceView.cacheWrites.find(process.id);
		if (write != m_traceView.cacheWrites.end())
		{
			report.Add(TooltipReport::Section, TCV("Cache write"));
			pair(TCV("State"), !write->second.end ? TCV("In progress") : (write->second.success ? TCV("Succeeded") : TCV("Failed")));
			if (write->second.end)
			{
				pair(TCV("Duration"), ToView(TimeToText(write->second.end - write->second.start).str));
				BinaryReader reader(write->second.stats.data(), 0, write->second.stats.size()); CacheSendStats stats;
				if (m_traceView.version < 45) { stats.sendFile.bytes = reader.Read7BitEncoded(); stats.sendFile.count = 1; }
				else stats.Read(reader, m_traceView.version);
				report.AddStats(stats, m_traceView.frequency);
			}
		}
		if (!process.breadcrumbs.empty()) { report.Add(TooltipReport::Section, TCV("Breadcrumbs")); report.Add(TooltipReport::Text, process.breadcrumbs); }
		}
		if (!process.logLines.empty())
		{
			report.interactive = true;
			report.diagnosticLayout = true;
			report.Add(TooltipReport::Section, TCV("Log"));
			for (auto& line : process.logLines) report.AddDiagnosticText(line.text, nullptr, 0, line.type);
		}
	}

	void Visualizer::PaintProcessTooltip(PaintContext& context, u64 playTime)
	{
		auto& process = m_traceView.GetProcess(m_processSelectedLocation);
		auto write = m_traceView.cacheWrites.find(process.id);
		u64 writeVersion = write == m_traceView.cacheWrites.end() ? 0 : write->second.end + 1;
		if (m_processReport.rows.empty() || m_processReport.detailsExpanded != m_config.ProcessTooltipDetailsExpanded || !(m_reportLocation == m_processSelectedLocation) || (!IsTooltipSelectionHeld(m_processReport) && (m_reportStop != process.stop || m_reportStatsSize != process.stats.size() || m_reportLogSize != process.logLines.size() || m_reportBreadcrumbSize != process.breadcrumbs.size() || m_reportCacheVersion != writeVersion)))
		{
			BuildProcessTooltip(m_processReport, process);
			m_reportLocation = m_processSelectedLocation; m_reportStop = process.stop;
			m_reportStatsSize = process.stats.size(); m_reportLogSize = process.logLines.size(); m_reportBreadcrumbSize = process.breadcrumbs.size(); m_reportCacheVersion = writeVersion;
		}
		u64 end = process.stop == ~u64(0) ? Max(playTime, process.start) : process.stop;
		m_processReport.rows[m_processReport.durationRow].value = TimeToText(end - process.start, true).str;
		PaintTooltipReport(context, m_processReport);
	}

	void Visualizer::PaintGraphTooltip(PaintContext& context)
	{
		auto& report = m_graphReport;
		if (!report.rows.empty() && m_graphReportStats == m_stats) { PaintTooltipReport(context, report); return; }
		report = {}; m_graphReportStats = m_stats;
		StringBuffer<> value;
		report.Add(TooltipReport::Title, TCV("Resource usage"));
		report.Add(TooltipReport::Note, TCV("Ctrl+wheel: graph height \u00B7 View: height presets"));
		auto pair = [&](StringView label, StringView text, COLORREF marker = ~0u) { report.Add(TooltipReport::Pair, label, text, {}, {}, marker); };
		if (m_stats.sessionIndex < m_traceView.sessions.size()) pair(TCV("Helper"), m_traceView.sessions[m_stats.sessionIndex].name);
		pair(TCV("Sample time"), ToView(TimeToText(m_stats.sampleTime, true).str));
		pair(TCV("CPU"), value.Clear().Appendf(TC("%.1f%%"), m_stats.cpuLoad * 100.0f), m_cpuColor);
		auto memPair = [&](StringView label, u64 avail, u64 total, COLORREF marker)
			{
				u64 used = total - Min(avail, total);
				u32 percent = total ? u32(100ull * used / total) : 0;
				pair(label, value.Clear().Appendf(TC("%u%% (%s / %s)"), percent, BytesToText(used, true).str, BytesToText(total, true).str), marker);
			};
		if (m_stats.memPhysicalTotal)
			memPair(TCV("Physical Mem"), m_stats.memPhysicalAvail, m_stats.memPhysicalTotal, m_memPhysicalColor);
		memPair(TCV("Commit Mem"), m_stats.memAvail, m_stats.memTotal, m_memColor);
		if (m_stats.memPageFileTotal && m_stats.memPageFileInUse)
		{
			u64 inUse = Min(m_stats.memPageFileInUse, m_stats.memPageFileTotal);
			pair(TCV("Page file"), value.Clear().Appendf(TC("%u%% (%s / %s)"), u32(100ull * inUse / m_stats.memPageFileTotal), BytesToText(inUse, true).str, BytesToText(m_stats.memPageFileTotal, true).str), m_memPageFileColor);
		}
		if (m_stats.recvBytes || m_stats.sendBytes)
		{
			pair(TCV("Receive"), value.Clear().Appendf(TC("%sit/s"), BytesToText(m_stats.recvBytesPerSecond * 8).str), m_recvColor);
			pair(TCV("Send"), value.Clear().Appendf(TC("%sit/s"), BytesToText(m_stats.sendBytesPerSecond * 8).str), m_sendColor);
		}
		if (m_stats.ping) pair(TCV("Ping"), ToView(TimeToText(m_stats.ping, false, m_traceView.frequency).str));
		if (m_stats.connectionCount) pair(TCV("Connections"), value.Clear().AppendValue(m_stats.connectionCount));
		for (auto& drive : m_stats.drives)
		{
			report.Add(TooltipReport::Section, value.Clear().Appendf(TC("Drive %c"), drive.first));
			pair(TCV("Busy"), value.Clear().Appendf(TC("%u%%"), drive.second.busyPercent), m_driveColor);
			pair(TCV("Read"), value.Clear().Appendf(TC("%s/s"), BytesToText(drive.second.readPerSecond).str));
			pair(TCV("Write"), value.Clear().Appendf(TC("%s/s"), BytesToText(drive.second.writePerSecond).str));
		}
		PaintTooltipReport(context, report);
	}

	void Visualizer::PaintActiveGraphTooltip(PaintContext& context)
	{
		if (m_activeGraphReport.rows.empty() || m_activeGraphReportCount != m_activeProcessCount)
		{
			m_activeGraphReport = {}; m_activeGraphReportCount = m_activeProcessCount;
			m_activeGraphReport.Add(TooltipReport::Title, TCV("Active processes"));
			StringBuffer<> count; count.AppendValue(m_activeProcessCount);
			m_activeGraphReport.Add(TooltipReport::Pair, TCV("Processes"), count, {}, {}, m_activeProcColor);
		}
		PaintTooltipReport(context, m_activeGraphReport);
	}

	void Visualizer::PaintWorkTooltip(PaintContext& context, u64 playTime)
	{
		if (m_workTrack >= m_traceView.workTracks.size() || m_workIndex >= m_traceView.workTracks[m_workTrack].records.size()) return;
		auto& work = m_traceView.workTracks[m_workTrack].records[m_workIndex];
		if (!work.description) return;
		auto& report = m_workReport;
		if (report.rows.empty() || m_workReportTrack != m_workTrack || m_workReportIndex != m_workIndex || (!IsTooltipSelectionHeld(report) && (m_workReportStop != work.stop || m_workReportRevision != work.entriesRevision)))
		{
			report = {};
			m_workReportTrack = m_workTrack; m_workReportIndex = m_workIndex;
			m_workReportStop = work.stop; m_workReportRevision = work.entriesRevision;
			report.Add(TooltipReport::Title, ToView(work.description));
			StringBuffer<> value;
			report.Add(TooltipReport::Pair, TCV("Started"), value.Appendf(TC("%s  (%s)"), TimeToText(work.start, true).str, GetWorldTime(work.start).data));
			report.durationRow = int(report.rows.size()); report.Add(TooltipReport::Pair, TCV("Duration"));
			if (!work.entries.empty()) report.Add(TooltipReport::Section, TCV("Activity"));
			for (size_t i = 0; i < work.entries.size(); ++i)
			{
				auto& entry = work.entries[i];
				if (!i)
				{
					u64 start = entry.startTime ? entry.startTime : entry.time;
					if (start > work.start && TimeToMs(start - work.start) > 1)
						report.Add(TooltipReport::Pair, TCV("Start delay"), ToView(TimeToText(start - work.start).str));
				}
				u64 time = entry.startTime ? entry.time - Min(entry.startTime, entry.time) : 0;
				if (!time)
					for (size_t j = i + 1; j < work.entries.size(); ++j)
					{
						auto& next = work.entries[j];
						if (next.startTime) continue;
						time = next.time - Min(next.time, entry.time); break;
					}
				if (!time && work.stop != ~u64(0)) time = work.stop - Min(work.stop, entry.time);
				value.Clear(); if (entry.count != 1) value.AppendValue(entry.count);
				report.Add(TooltipReport::Stat, ToView(entry.text), value, !time && work.stop == ~u64(0) ? TCV("In progress") : ToView(TimeToText(time).str));
				report.rows.back().indent = entry.startTime ? 1 : 0;
			}
		}
		u64 end = work.stop == ~u64(0) ? Max(playTime, work.start) : Max(work.stop, work.start);
		report.rows[report.durationRow].value = TimeToText(end - work.start, true).str;
		PaintTooltipReport(context, report);
	}
}
