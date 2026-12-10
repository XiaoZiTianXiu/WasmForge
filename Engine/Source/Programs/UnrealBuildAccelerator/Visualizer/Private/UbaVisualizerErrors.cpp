// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizer.h"

namespace uba
{
	bool Visualizer::AutoShowFirstError()
	{
		// The scheduler's aggregate count can arrive one update before process
		// details. Defer auto-popup until there is something real to show; this also
		// prevents Ctrl-C cleanup errors from flashing an empty card before their
		// cancellation exits have been parsed and filtered.
		if (!m_traceView.finished && m_traceView.failedProcesses.empty() && GetVisibleErrorCount()) return false;
		if (!GetVisibleErrorCount())
		{
			bool dismissed = m_errorsSelected;
			if (dismissed) { m_selectionPinned = false; Unselect(); }
			if (m_traceView.processCancellationObserved) m_firstErrorObserved = false;
			return dismissed;
		}
		if (m_firstErrorObserved) return false;
		m_firstErrorObserved = true;
		if (!m_config.AutoShowFirstError) return false;
		Unselect();
		m_errorsSelected = true;
		m_selectionPinned = true;
		m_tooltipScroll = 0;
		m_tooltipActionStatus.clear();
		// Loading a completed trace can precede the first header paint. Never depend
		// on the mouse position or a previous trace's hit rectangle in that case.
		m_tooltipAnchor = m_errorCountRect.right > m_errorCountRect.left
			? POINT{m_errorCountRect.left, m_errorCountRect.bottom}
			: POINT{8, m_defaultFont.height + 4};
		return true;
	}

	static LogEntryType DiagnosticSeverity(StringView text, LogEntryType fallback)
	{
		// Frontends frequently record compiler output as Info. Recognize diagnostic
		// prefixes too, without coloring filenames such as Error.cpp or -Werror.
		for (u32 at = 0; at < text.count; ++at)
		{
			if (at && text.data[at - 1] != ' ' && text.data[at - 1] != '\t' && text.data[at - 1] != ':') continue;
			for (auto word : {TCV("error"), TCV("warning")})
			{
				u32 end = at;
				for (u32 i = 0; i < word.count && end < text.count; ++i, ++end)
				{
					tchar c = text.data[end];
					if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
					if (c != word.data[i]) break;
				}
				if (end != at + word.count || end == text.count) continue;
				bool space = text.data[end] == ' ' || text.data[end] == '\t';
				while (end < text.count && (text.data[end] == ' ' || text.data[end] == '\t')) ++end;
				bool code = false;
				if (space)
					while (end < text.count && ((text.data[end] >= 'A' && text.data[end] <= 'Z') || (text.data[end] >= '0' && text.data[end] <= '9')))
					{
						code |= text.data[end] >= '0' && text.data[end] <= '9'; ++end;
					}
				if (end < text.count && text.data[end] == ':' && (!space || code || end == at + word.count + 1))
					return word.count == 5 ? LogEntryType_Error : LogEntryType_Warning;
			}
		}
		return fallback;
	}

	bool TooltipReport::AddDiagnosticText(const TString& log, size_t* cursor, u64 deadline, LogEntryType severity)
	{
		auto& report = *this;
		StringBuffer<> text;
		auto addRow = [&](TooltipReport::Kind kind, StringView value, bool continuation)
		{
			report.Add(kind, value);
			report.rows.back().copyContinuation = continuation;
		};
		auto addDiagnostic = [&](StringView line, bool continuation = false)
		{
			// UbaObjTool and other tools append an absolute filename in parentheses.
			// Give it its own quieter row, leaving the error itself easy to scan.
			// Link detection never probes the local filesystem; the path can be remote.
			if (line.count && line.data[line.count - 1] == ')')
				for (u32 i = 1; i + 4 < line.count; ++i)
				{
					if (line.data[i - 1] != ' ' || line.data[i] != '(') continue;
					tchar drive = line.data[i + 1];
					bool drivePath = ((drive >= 'a' && drive <= 'z') || (drive >= 'A' && drive <= 'Z')) && line.data[i + 2] == ':' && (line.data[i + 3] == '\\' || line.data[i + 3] == '/');
					if (!drivePath && line.data[i + 1] != '/') continue;
					StringView path(line.data + i + 1, line.count - i - 2);
					addRow(TooltipReport::Text, StringView(line.data, i), continuation);
					addRow(IsSourceFilePath(path) ? TooltipReport::SourceLink : TooltipReport::Note, StringView(line.data + i, line.count - i), true);
					if (report.rows.back().kind == TooltipReport::SourceLink) report.rows.back().source.path.assign(path.data, path.count);
					return;
				}
			// Also recognize a standalone path without a compiler line/column suffix.
			StringView path = line;
			if (path.count > 1 && path.data[0] == '"' && path.data[path.count - 1] == '"') path = StringView(path.data + 1, path.count - 2);
			if (!IsSourceFilePath(path))
			{
				u32 position = 0, begin = 0, length = 0;
				bool continues = continuation;
				while (FindDiagnosticPath(line, position, begin, length))
				{
					if (begin > position) { addRow(TooltipReport::Text, StringView(line.data + position, begin - position), continues); continues = true; }
					StringView target(line.data + begin, length);
					addRow(TooltipReport::SourceLink, target, continues);
					report.rows.back().source.path.assign(target.data, target.count);
					continues = true;
					position = begin + length;
				}
				if (position)
				{
					if (position < line.count) addRow(TooltipReport::Text, StringView(line.data + position, line.count - position), true);
					return;
				}
			}
			addRow(IsSourceFilePath(path) ? TooltipReport::SourceLink : TooltipReport::Text, line, continuation);
			if (report.rows.back().kind == TooltipReport::SourceLink) report.rows.back().source.path.assign(path.data, path.count);
		};
		// A log entry can contain several lines. Keep notes, source excerpts and
		// caret lines as context; compiler errors aren't always tagged Error.
		u32 lines = 0;
		for (size_t begin = cursor ? *cursor : 0; begin < log.size();)
		{
			size_t end = begin;
			while (end < log.size() && log[end] != '\n' && log[end] != '\r') ++end;
			StringView line(log.data() + begin, u32(end - begin));
			size_t firstRow = report.rows.size();
			SourceLocation source; u32 message = 0; bool includedFrom = false;
			if (ParseDiagnosticSource(line, source, message, &includedFrom))
			{
				text.Clear().Append(source.path).Appendf(TC(":%u"), source.line);
				if (source.column) text.Appendf(TC(":%u"), source.column);
				// Preserve include-stack context and punctuation in the displayed
				// (and copied) line; only the parsed filename goes to the opener.
				report.Add(TooltipReport::SourceLink, includedFrom ? StringView(line.data, message) : StringView(text));
				report.rows.back().source = std::move(source);
				if (message < line.count) addDiagnostic(StringView(line.data + message, line.count - message), true);
			}
			else if (line.count) addDiagnostic(line);
			else report.Add(TooltipReport::Spacer, {});
			LogEntryType lineSeverity = DiagnosticSeverity(line, severity);
			for (size_t i = firstRow; i < report.rows.size(); ++i) report.rows[i].severity = lineSeverity;
			begin = end;
			if (begin < log.size() && log[begin++] == '\r' && begin < log.size() && log[begin] == '\n') ++begin;
			if (cursor)
			{
				*cursor = begin;
				if (begin < log.size() && (++lines == 64 || (deadline && GetTime() >= deadline))) return false;
			}
		}
		return true;
	}

	void Visualizer::BuildErrorTooltip(TooltipReport& report, bool incremental)
	{
		StringBuffer<> text;
		if (!incremental || !report.buildProgress.pending || report.buildProgress.failureCount > m_traceView.failedProcesses.size())
		{
			report = {}; report.interactive = true; report.diagnosticLayout = true;
			report.incrementalLayout = incremental;
			report.buildProgress.pending = true;
			report.buildProgress.failureCount = m_traceView.failedProcesses.size();
			u32 count = GetVisibleErrorCount();
			report.Add(TooltipReport::Title, text.Appendf(TC("%u %s"), count, count == 1 ? TC("error") : TC("errors")));
			if (m_traceView.failedProcesses.empty())
				report.Add(TooltipReport::Text, TCV("The trace reports errors but contains no matching failed-process details yet."));
			else if (m_traceView.failedProcesses.size() != count)
				report.Add(TooltipReport::Note, text.Clear().Appendf(TC("%u recorded failed attempts. Retries or missing records can differ from the build error count."), u32(m_traceView.failedProcesses.size())));
		}
		auto& progress = report.buildProgress;
		const u64 deadline = incremental ? GetTime() + MsToTime(4) : 0;
		u32 entries = 0;
		while (progress.failure < progress.failureCount)
		{
			auto& location = m_traceView.failedProcesses[progress.failure];
			auto& process = m_traceView.GetProcess(location);
			if (!progress.groupStarted)
			{
				report.errorGroups.emplace_back().firstRow = u32(report.rows.size());
				report.Add(TooltipReport::Section, process.description);
				report.rows.back().copyBlankLineBefore = report.errorGroups.size() > 1;
				// Trace exit codes are u32; show negative Windows statuses as signed.
				report.Add(TooltipReport::Note, text.Clear().Appendf(TC("%s \u00B7 process %u \u00B7 exit %d"), m_traceView.GetSession(location).name.c_str(), process.id, int(process.exitCode)));
				if (process.logLines.empty()) report.Add(TooltipReport::Text, TCV("No diagnostic output was recorded for this process."));
				progress.groupStarted = true;
			}
			while (progress.log < process.logLines.size())
			{
				if (!report.AddDiagnosticText(process.logLines[progress.log].text, incremental ? &progress.offset : nullptr, deadline, process.logLines[progress.log].type)) return;
				++progress.log; progress.offset = 0;
				if (incremental && (++entries >= 64 || GetTime() >= deadline)) return;
			}
			report.errorGroups.back().endRow = u32(report.rows.size());
			++progress.failure; progress.log = 0; progress.groupStarted = false;
			if (incremental && (++entries >= 64 || GetTime() >= deadline)) return;
		}
		progress.pending = false;
	}

	void Visualizer::PaintErrorTooltip(PaintContext& context)
	{
		u32 errorCount = GetVisibleErrorCount();
		// Finish the current snapshot before accepting another live revision.
		// Otherwise incoming failures can restart a multi-paint layout indefinitely.
		if (m_errorReport.buildProgress.pending)
			BuildErrorTooltip(m_errorReport, true);
		else if (!m_errorReport.layoutProgress.pending && (m_errorReport.rows.empty() || (!IsTooltipSelectionHeld(m_errorReport) && (m_errorReportCount != errorCount || m_errorReportFailures != m_traceView.failedProcesses.size()))))
		{
			BuildErrorTooltip(m_errorReport, PLATFORM_WINDOWS);
			m_errorReportCount = errorCount; m_errorReportFailures = m_traceView.failedProcesses.size();
		}
		PaintTooltipReport(context, m_errorReport);
	}
}
