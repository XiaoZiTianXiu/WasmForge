// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define wmain FixtureReplayMain
#include "ReplayRegression.cpp"
#undef wmain
#include "UbaSessionInfo.h"

struct ErrorContext : VisualizerBackend::PaintContext
{
	VisualizerBackend::Font font; SIZE size{1100, 700}; int measurements = 0, lines = 0, fills = 0;
	COLORREF color = 0;
	struct DrawnText { TString text; COLORREF color; int x; RECT clip; };
	struct Fill { RECT rect; BrushHandle brush; };
	Vector<Fill> painted;
	Vector<DrawnText> drawnText;
	SIZE GetClientSize() override { return size; }
	void SetPen(PenHandle) override {} void SetBrush(BrushHandle) override {}
	void SetFont(const VisualizerBackend::Font& f, bool = false) override { font = f; }
	void SetTextColor(COLORREF value) override { color = value; } COLORREF GetTextColor() override { return color; }
	VisualizerBackend::Font& GetFont() override { return font; }
	void Text(int x, int, StringView text, const RECT* clip) override { drawnText.push_back({TString(text.data, text.count), color, x, clip ? *clip : RECT{}}); }
	void FillRect(const RECT& rect, BrushHandle brush) override { ++fills; painted.push_back({rect, brush}); }
	void Rectangle(int,int,int,int) override {} void Line(int,int,int,int) override { ++lines; }
	void Polyline(u32,const Vector<POINT>&) override {} void PolyPolyline(const POINT*,const u32*,u32) override {}
	SIZE GetTextSize(StringView text) override { ++measurements; return {int(text.count) * 7, font.height}; }
	void DrawCached(TraceView::BitmapCache&, RECT, VisualizerBackend::Font&, RECT, const Function<void(PaintContext&)>&) override {}
	POINT GetCursorClientPos() override { return {180, 12}; }
};
struct ErrorBackend : HeadlessBackend
{
	ErrorContext context;
	uintptr_t nextBrush = 100;
	PaintContext* CreateContext(int, int) override { return &context; }
	BrushHandle CreateSolidBrush(COLORREF) override { return reinterpret_cast<BrushHandle>(nextBrush++); }
};
struct ErrorView : Visualizer
{
	using Visualizer::Visualizer;
	int opened = 0; SourceLocation target; bool openResult = true;
	bool OpenSourceFile(const SourceLocation& value) override { ++opened; target = value; return openResult; }
};

int wmain(int argc, wchar_t** argv)
{
	SourceLocation source; u32 offset = 0;
	u32 pathBegin = 0, pathLength = 0;
	for (auto text : {TC("file=d:/devel/fn/engine/source/runtime/core/public/misc/textfilter.h"), TC("compile-primary=d:/devel/fn/engine/intermediate/build/win64/x64/blankprogramiwyu/development/core/h/58/textfilter.h.cpp"), TC("whyinclude: recursive oracle report: D:/devel/temp/wi-5550/run/jobs/364/minimality.json"), TC("report: /tmp/whyinclude/minimality.json"), TC("report=\"D:/My Project/report.json\"")})
		Check(FindDiagnosticPath(ToView(text), 0, pathBegin, pathLength) && IsSourceFilePath(StringView(text + pathBegin, pathLength)), "embedded audit/report paths and quoted spaces are recognized");
	for (auto text : {TC("report: https://example.com/report.json"), TC("report: file:///tmp/report.json"), TC("report: //host/share/report.json"), TC("report: \\\\host\\report.json"), TC("file=D:/payload.exe"), TC("file=D:/foo.cpp:stream"), TC("file=D:/payload.cmd")})
		Check(!FindDiagnosticPath(ToView(text), 0, pathBegin, pathLength), "embedded links retain safe path restrictions and do not salvage URI/UNC suffixes");
	for (auto text : {TC("C:\\My Project\\Foo.cpp(42,7): error C2065: undefined name"), TC("C:\\My Project\\Foo.cpp:42:7: error: undefined name"), TC("\"C:\\My Project\\Foo.cpp\"(42,7): error C2065: undefined name")})
	{
		Check(ParseDiagnosticSource(ToView(text), source, offset), "MSVC/Clang/quoted source diagnostic");
		Check(source.path == TC("C:\\My Project\\Foo.cpp") && source.line == 42 && source.column == 7 && ToView(text + offset).StartsWith(TCV("error")), "path with spaces, line, column and diagnostic suffix retained");
	}
	Check(ParseDiagnosticSource(TCV("/src/Engine/Private/Foo.cpp:12: error: bad type"), source, offset) && source.line == 12 && !source.column, "POSIX source location");
	Check(ParseDiagnosticSource(TCV("../../Engine/Foo.h(9): note: declared here"), source, offset), "relative note location remains clickable for host resolution");
	struct IncludeCase { const tchar* text; const tchar* path; u32 line, column; };
	for (auto example : {
		IncludeCase{TC("In file included from D:/devel/fn/Engine/Source/Runtime/Core/Private/ProfilingDebugging/MemoryTrace.cpp:25:"), TC("D:/devel/fn/Engine/Source/Runtime/Core/Private/ProfilingDebugging/MemoryTrace.cpp"), 25, 0},
		IncludeCase{TC("In file included from /src/Engine/Core.h:12,"), TC("/src/Engine/Core.h"), 12, 0},
		IncludeCase{TC("                 from Runtime/TraceLog/Public\\Trace/Detail/Important/ImportantLogScope.inl:248:49:"), TC("Runtime/TraceLog/Public\\Trace/Detail/Important/ImportantLogScope.inl"), 248, 49},
		IncludeCase{TC("\tfrom \"C:\\My Project\\Foo.cpp\":42:7,"), TC("C:\\My Project\\Foo.cpp"), 42, 7},
		IncludeCase{TC("In file included from ../Engine/Foo.h:9"), TC("../Engine/Foo.h"), 9, 0},
		IncludeCase{TC("from /src/Foo.h:9:2"), TC("/src/Foo.h"), 9, 2}})
	{
		bool includedFrom = false;
		Check(ParseDiagnosticSource(ToView(example.text), source, offset, &includedFrom) && includedFrom, "include-stack prefixes and continuation lines are recognized");
		Check(source.path == example.path && source.line == example.line && source.column == example.column && offset == ToView(example.text).count, "include-stack target excludes prose and keeps exact line/column");
	}
	bool includedFrom = true;
	Check(ParseDiagnosticSource(TCV("Foo.cpp:25: error: invalid"), source, offset, &includedFrom) && !includedFrom, "ordinary diagnostic resets include-context flag");
	for (auto text : {TC("In file included from https://host/Foo.h:9:"), TC("In file included from C:/payload.exe:9:"), TC("from \\\\host\\share\\Foo.h:9:"), TC("from C:/Foo.cpp:stream:9:"), TC("In file included from Foo.h:0:"), TC("from Foo.h:4294967296:"), TC("from Foo.h:9:0:"), TC("In file included from "), TC("")})
		Check(!ParseDiagnosticSource(ToView(text), source, offset, &includedFrom) && !includedFrom, "include links preserve path safety and reject invalid locations");
	for (auto text : {TC("https://host/a.cpp:1: error"), TC("C:\\payload.exe(1): error"), TC("C:\\a.cpp:stream(1): error"), TC("\\\\server\\share\\a.cpp(1): error"), TC("C:\\a.cpp(4294967296): error"), TC("C:\\a.cmd(1): error"), TC("file:///C:/a.cpp:1: error")})
		Check(!ParseDiagnosticSource(ToView(text), source, offset), "unsafe or malformed targets remain plain diagnostic text");
	Vector<SessionInfoField> fields;
	ParseSessionInfo(TCV("CPU:32 @ 2.6GHz Mem:246gb Cas:18.2gb/20.0gb Zone:us-east-1c, SentryEnabled, AWS: i-0c3149bd1fff20d38 spot/autoscale, Linux/Wine-11.5, NativeSock, r6a.8xlarge"), fields);
	Check(fields.size() == 10, "agent metadata separates ten distinct fields");
	Check(fields[0].name == TC("CPU") && fields[0].value == TC("32 @ 2.6GHz") && fields[1].name == TC("Memory") && fields[2].name == TC("Cache") && fields[3].value == TC("us-east-1c"), "CPU/memory/cache/zone retain values");
	Check(fields[5].name == TC("AWS instance") && fields[5].value == TC("i-0c3149bd1fff20d38") && fields[6].value == TC("spot/autoscale") && fields[9].value == TC("r6a.8xlarge"), "cloud identity and unknown descriptions are retained separately");
	fields.clear();
	ParseSessionInfo(TCV("CPU[Neoverse-N1]:32 @ ~2.5GHz Arch:arm64 Mem:61gb Cas:0b/20.0gb"), fields);
	Check(fields.size() == 5 && fields[0].name == TC("CPU") && fields[0].value == TC("32 @ ~2.5GHz"), "a bracketed cpu entry keeps its own field rather than falling back to details");
	Check(fields[1].name == TC("Processor") && fields[1].value == TC("Neoverse-N1") && fields[2].name == TC("Architecture") && fields[2].value == TC("arm64"), "the bracketed processor name and the architecture become fields of their own");
	Check(fields[3].name == TC("Memory") && fields[4].name == TC("Cache"), "later keys still parse after the bracketed entry");
	fields.clear();
	ParseSessionInfo(TCV("CPU:32 @ ?GHz Arch:arm64 Mem:61gb"), fields);
	Check(fields.size() == 3 && fields[0].value == TC("32 @ ?GHz") && fields[1].name == TC("Architecture") && fields[2].name == TC("Memory"), "an unidentified processor reports no processor field at all");
	fields.clear();
	ParseSessionInfo(TCV("CPU[Intel(R) Xeon(R) Platinum 8375C CPU @ 2.90GHz]:2x64 @ 3.2GHz Arch:x64 Mem:256gb"), fields);
	Check(fields.size() == 4 && fields[0].value == TC("2x64 @ 3.2GHz") && fields[1].value == TC("Intel(R) Xeon(R) Platinum 8375C CPU @ 2.90GHz") && fields[2].value == TC("x64"), "a brand string containing spaces and its own clock stays inside the processor field");
	fields.clear();
	ParseSessionInfo(TCV("CPU[unterminated:32 Mem:61gb"), fields);
	Check(fields.size() == 2 && fields[0].name == TC("Details") && fields[1].name == TC("Memory"), "an unterminated bracket is left as plain detail text");

	TestLogger logger; ErrorBackend backend; VisualizerConfig config(TC("")); ErrorView v(config, logger, backend);
	Check(config.AutoShowFirstError, "first-error popup defaults on for configurations without the new setting");
	auto& trace = v.m_traceView; auto& reader = v.m_trace; auto& context = backend.context;
	trace.version = TraceVersion; trace.frequency = GetFrequency(); trace.timeMultiplier = 1;
	trace.sessions.emplace_back(); trace.sessions[0].name = TC("Local"); reader.m_sessionIndexToSession.push_back(0);
	trace.sessions.emplace_back(); trace.sessions[1].name = TC("Helper"); reader.m_sessionIndexToSession.push_back(1); reader.m_sessionIndexToSession.push_back(1);
	v.m_clientWidth = 1100; v.m_clientHeight = 700; v.UpdateDefaultFont(); v.UpdateProcessFont(); v.InitBrushes();
	v.m_errorGroupBrush = reinterpret_cast<BrushHandle>(1);
	u32 nextId = 100;
	auto exit = [&](u32 code, const tchar* diagnostic, bool killed = false, u32 wireSession = 0, bool reuse = false) {
		u32 id = nextId++;
		auto* process = reader.ProcessBegin(trace, wireSession, id, 0, TC("Module.Foo.cpp"), {}, TraceView::ProcessType_Normal, TC("cl.exe"));
		if (killed) process->killReason = TC("mem");
		u8 data[8192]; BinaryWriter writer(data, 0, sizeof(data));
		writer.WriteByte(reuse ? TraceType_ProcessEnvironmentUpdated : TraceType_ProcessExited); writer.Write7BitEncoded(1000); writer.WriteU32(id);
		if (reuse) writer.WriteString(TCV("Next.cpp"));
		writer.WriteU32(code);
		ProcessStats ps; SessionStats ss; StorageStats storage; KernelStats kernel;
		ps.Write(writer); if (!reuse || wireSession) ss.Write(writer); storage.Write(writer); kernel.Write(writer);
		if (reuse) { BinaryWriter::PreparedLongString breadcrumbs(TCV(""), 20); writer.WriteLongString(breadcrumbs); }
		if (diagnostic) { writer.WriteByte(LogEntryType_Info); writer.WriteString(ToView(diagnostic)); }
		writer.WriteByte(255);
		BinaryReader event(data, 0, writer.GetPosition());
		Check(reader.ReadTrace(trace, event, 500) && event.GetPosition() == 0, "future errors stay hidden during replay");
		Check(reader.ReadTrace(trace, event, 1000), "read actual failure event");
	};
	exit(0, nullptr); exit(ProcessCancelExitCode, nullptr); exit(1, nullptr, true);
	Check(trace.failedProcesses.empty(), "success, cancellation and memory kills are not error entries");
	exit(1, TC("C:\\My Project\\Foo.cpp(42,7): error C2065: unknown symbol\r\nC:\\My Project\\Foo.h:9:2: note: declared here"));
	exit(2, nullptr, false, 2); // Reconnected wire ID refers to physical helper 1.
	exit(3, TC("../Engine/Other.cpp:17: error: missing member"), false, 0, true);
	Check(trace.failedProcesses.size() == 3 && trace.failedProcesses[1].sessionIndex == 1 && trace.GetProcess(trace.failedProcesses[2]).exitCode == 3, "index includes reuse failures and maps reconnected session IDs");
	Check(trace.sessions[0].processErrorCount == 2 && trace.sessions[1].processErrorCount == 1, "failure counts are cached on their physical sessions, including reuse and reconnect events");
	context.drawnText.clear();
	trace.sessions[0].proxyName = TC("proxy-east");
	trace.sessions[0].memTotal = 1000; trace.sessions[0].memAvail.push_back(400);
	trace.sessions[0].updates = {0, MsToTime(1000)};
	trace.sessions[0].networkRecv = {0, 100}; trace.sessions[0].networkSend = {0, 200};
	trace.sessions[0].storedFilesCount = 3; trace.sessions[0].fetchedFilesCount = 5;
	v.PaintSessionHeader(context, trace.sessions[0], 0, v.GetSummaryHeight());
	bool pluralErrors = false, proxyClient = false, compactMemory = false, received = false, sent = false, connected = false;
	for (auto& draw : context.drawnText)
	{
		pluralErrors |= draw.text == TC("2 errors") && draw.color == v.m_textErrorColor;
		proxyClient |= draw.text == TC("Proxy: proxy-east");
		compactMemory |= draw.text.find(TC("Mem ")) == 0 && draw.text.find('/') == TString::npos;
		received |= draw.text.find(TC("Recv ")) == 0;
		sent |= draw.text.find(TC("Sent ")) == 0;
		connected |= draw.text.find(TC("Connected")) != TString::npos;
	}
	Check(pluralErrors, "session header shows its plural failure count in the error color");
	Check(proxyClient && compactMemory && !received && !sent && !connected, "local session header shows proxy use and used memory without helper transfer totals, redundant Connected text or rates");
	v.SyncSessionDisplay(); v.m_sessionDisplay[1].collapseOverride = 1;
	trace.sessions[1].proxyCreated = true; trace.sessions[1].proxyName = TC("proxy-west");
	trace.sessions[1].networkRecv = {0, 300}; trace.sessions[1].networkSend = {0, 400};
	trace.sessions[1].storedFilesCount = 7; trace.sessions[1].fetchedFilesCount = 11;
	trace.sessions[1].connectedSpans = {{MsToTime(100), MsToTime(300)}, {MsToTime(500), MsToTime(900)}};
	trace.sessions[1].disconnectTime = 1;
	v.m_sessionHeaderHasErrors = true; v.m_sessionHeaderHasProxy = true;
	context.drawnText.clear();
	v.PaintSessionHeader(context, trace.sessions[1], 1, v.GetSummaryHeight() + v.m_sessionStepY);
	bool singleError = false, proxyHost = false, helperRecv = false, helperSent = false, fullDone = false, helperNameMuted = false;
	int statusX = -1;
	int helperRecvX = -1, helperSentX = -1;
	for (auto& draw : context.drawnText)
	{
		singleError |= draw.text == TC("1 error") && draw.color == v.m_textErrorColor;
		proxyHost |= draw.text == TC("Proxy host: proxy-west");
		helperNameMuted |= draw.text == TC("Helper") && draw.color == v.m_mutedColor;
		if (draw.text.find(TC("Disconnected")) == 0) { fullDone = draw.clip.right - draw.clip.left >= int(draw.text.size()) * 7; statusX = draw.x; }
		if (draw.text == TC("Recv 11 files / 400b")) { helperRecv = true; helperRecvX = draw.x; }
		if (draw.text == TC("Sent 7 files / 300b")) { helperSent = true; helperSentX = draw.x; }
	}
	u32 connectedFills = 0; for (auto& fill : context.painted) connectedFills += fill.brush == v.m_sessionConnectedBrush[0];
	Check(v.IsSessionCollapsed(1) && singleError && proxyHost && helperRecv && helperSent && fullDone && helperNameMuted, "collapsed disconnected proxy helper header shows its muted identity, complete state, error, proxy role and correctly directed cumulative transfer totals");
	Check(statusX - v.GetSessionLinkRect(1, v.GetSummaryHeight() + v.m_sessionStepY).right >= 8, "helper status keeps clear space after the optional link glyph");
	Check(connectedFills == 2, "collapsed helper header preserves each connected interval as a timeline-aligned background shade");
	trace.sessions[1].name = TC("a-much-longer-helper-name"); trace.sessions[1].fetchedFilesCount = 999; trace.sessions[1].storedFilesCount = 2;
	context.drawnText.clear();
	v.PaintSessionHeader(context, trace.sessions[1], 1, v.GetSummaryHeight() + v.m_sessionStepY);
	int changedRecvX = -1, changedSentX = -1;
	for (auto& draw : context.drawnText)
	{
		if (draw.text.find(TC("Recv 999 files / ")) == 0) changedRecvX = draw.x;
		if (draw.text.find(TC("Sent 2 files / ")) == 0) changedSentX = draw.x;
	}
	Check(helperRecvX == changedRecvX && helperSentX == changedSentX, "helper comparison columns stay aligned when names and counts have different widths");
	v.m_sessionHeaderHasErrors = false; v.m_sessionHeaderHasProxy = false; trace.sessions[1].processErrorCount = 0; trace.sessions[1].proxyCreated = false; trace.sessions[1].proxyName.clear();
	context.drawnText.clear();
	v.PaintSessionHeader(context, trace.sessions[1], 1, v.GetSummaryHeight() + v.m_sessionStepY);
	int noProxyRecvX = -1; bool proxyText = false;
	for (auto& draw : context.drawnText) { if (draw.text.find(TC("Recv ")) == 0) noProxyRecvX = draw.x; proxyText |= draw.text.find(TC("Proxy")) == 0; }
	Check(noProxyRecvX < helperRecvX && !proxyText, "error and proxy rails consume no header space when no helper uses them");
	trace.sessions[1].processErrorCount = 1;
	Check(!v.AutoShowFirstError() && !v.m_firstErrorObserved, "failed attempts alone do not auto-popup before the scheduler reports an error");
	trace.progressErrorCount = 3; trace.progressProcessesTotal = 12345; trace.progressProcessesDone = 1000;
	v.m_tooltipScroll = 80; v.m_processSelected = true;
	Check(v.UpdateTrace() && v.m_errorsSelected && v.m_selectionPinned && !v.m_processSelected && v.m_tooltipScroll == 0, "first error received by the update loop pins the report and replaces stale selections");
	v.m_selectionPinned = false; v.Unselect();
	Check(!v.AutoShowFirstError() && !v.m_errorsSelected, "dismissed errors do not reopen on the next update");
	v.Reset();
	Check(!v.AutoShowFirstError() && !v.m_selectionPinned, "seek/layout reset does not rearm first-error popup or leave an empty pinned selection");
	v.m_firstErrorObserved = false; v.m_config.AutoShowFirstError = false;
	Check(!v.AutoShowFirstError() && !v.m_errorsSelected, "disabled option suppresses automatic display");
	v.m_config.AutoShowFirstError = true;
	Check(!v.AutoShowFirstError(), "enabling after an already observed error applies to the next build");
	v.m_errorsSelected = true;
	for (bool panel : {false, true})
	for (int width : {450, 600, 1100})
	{
		v.m_config.ActiveWorkView = panel; v.m_clientWidth = width; context.size.cx = width;
		if (panel) v.PaintActiveWorkView(context); else v.PaintSummary(context);
		Check(v.m_errorCountRect.right > v.m_errorCountRect.left, "nonzero error count has a visible hit region in every header");
		Visualizer::HitTestResult hit;
		v.HitTest(hit, context, {v.m_errorCountRect.left + 1, v.m_errorCountRect.top + 1});
		Check(hit.errorsSelected && !hit.processSelected, "hovering count targets errors in overview and Active Work");
	}
	v.m_config.ActiveWorkView = false; v.m_clientWidth = context.size.cx = 1100;
	context.painted.clear();
	v.PaintErrorTooltip(context);
	Check(v.m_tooltipBounds.right - v.m_tooltipBounds.left <= context.size.cx * 85 / 100 && v.m_tooltipBounds.bottom - v.m_tooltipBounds.top < context.size.cy * 9 / 10, "large error cards leave a clear outside dismissal gutter");
	Check(!context.painted.empty() && context.painted[0].brush == v.m_tooltipBackgroundBrush, "error card retains its neutral background behind the header, footer and gutters");
	u32 groups = 0, links = 0; bool missing = false;
	for (auto& row : v.m_errorReport.rows) { groups += row.kind == TooltipReport::Section; links += row.kind == TooltipReport::SourceLink; missing |= row.label == TC("No diagnostic output was recorded for this process."); }
	Check(groups == 3 && links == 3 && missing, "three failures include notes, source links and honest missing-output placeholder");
	auto& report = v.m_errorReport;
	Check(report.errorGroups.size() == 3, "each failed process has one distinct error block");
	for (size_t i = 0; i < report.errorGroups.size(); ++i)
	{
		auto& group = report.errorGroups[i];
		Check(report.rows[group.firstRow].label == TC("Module.Foo.cpp"), "error headings have no numbering");
		Check(report.layoutRows[group.firstRow].errorHeading && report.tops[group.firstRow] - group.top >= 8, "error heading has inset padding instead of a separator");
		Check(group.endRow > group.firstRow + 1 && group.bottom > report.tops[group.endRow - 1], "block covers all metadata and diagnostic rows");
		if (i) Check(group.firstRow == report.errorGroups[i - 1].endRow && group.top - report.errorGroups[i - 1].bottom >= 10, "adjacent errors have distinct neutral gutters and contiguous logical rows");
	}
	u32 paintedGroups = 0;
	for (auto& fill : context.painted)
		if (fill.brush == v.m_errorGroupBrush)
		{
			Check(fill.rect.left > v.m_tooltipBounds.left && fill.rect.right < v.m_tooltipBounds.right, "error blocks retain neutral side insets");
			++paintedGroups;
		}
	Check(paintedGroups == 3, "all errors use the same red background with one cached rectangle each");
	Check(report.copyText.find(TC("1. Module.Foo.cpp")) == TString::npos, "clipboard report is also unnumbered");
	Check(report.copyText.find(TC("\r\n\r\nModule.Foo.cpp")) != TString::npos, "clipboard separates distinct errors with one blank line");
	auto& firstLocation = trace.failedProcesses[0];
	auto& firstFailure = trace.sessions[firstLocation.sessionIndex].processors[firstLocation.processorIndex].processes[firstLocation.processIndex];
	{
		auto previousLogs = firstFailure.logLines;
		firstFailure.logLines.clear();
		firstFailure.logLines.push_back({TC("whyinclude: cumulative include removal audit: file=d:/devel/fn/engine/source/runtime/core/public/misc/textfilter.h compile-primary=d:/devel/fn/engine/intermediate/build/win64/x64/blankprogramiwyu/development/core/h/58/textfilter.h.cpp\nwhyinclude: targeted audit cannot bind projected directive at offset 574 to selected provider in d:/devel/fn/engine/source/runtime/core/public/misc/textfilter.h\nwhyinclude: recursive oracle report: D:/devel/temp/wi-5550/run/jobs/364/minimality.json\nwhyinclude: minimality audit incomplete: time-limit; no absent dependency certified"), LogEntryType_Info});
		TooltipReport audit; v.BuildErrorTooltip(audit);
		v.PaintTooltipReport(context, audit);
		u32 auditLinks = 0; bool headerPath = false, primaryPath = false, reportPath = false;
		for (auto& row : audit.rows) if (row.kind == TooltipReport::SourceLink && row.source.path.find(TC("devel/")) != TString::npos)
		{
			++auditLinks;
			headerPath |= row.source.path == TC("d:/devel/fn/engine/source/runtime/core/public/misc/textfilter.h");
			primaryPath |= row.source.path == TC("d:/devel/fn/engine/intermediate/build/win64/x64/blankprogramiwyu/development/core/h/58/textfilter.h.cpp");
			reportPath |= row.source.path == TC("D:/devel/temp/wi-5550/run/jobs/364/minimality.json");
		}
		Check(auditLinks == 4 && headerPath && primaryPath && reportPath, "exact whyinclude audit produces four clickable occurrences with clean targets");
		Check(audit.copyText.find(TC("file=d:/devel/fn/engine/source/runtime/core/public/misc/textfilter.h compile-primary=d:/devel/fn/engine/intermediate/build/win64/x64/blankprogramiwyu/development/core/h/58/textfilter.h.cpp")) != TString::npos, "copy rejoins clickable path fragments onto their original diagnostic line");
		Check(audit.copyText.find(TC("file=\r\n")) == TString::npos, "copy does not insert UI row breaks before inline paths");
		firstFailure.logLines = std::move(previousLogs);
	}
	u32 originalCode = firstFailure.exitCode;
	struct ExitExample { u32 code; const tchar* expected; };
	for (auto example : {ExitExample{1, TC("exit 1")}, ExitExample{0x7fffffffu, TC("exit 2147483647")}, ExitExample{0x80000000u, TC("exit -2147483648")}, ExitExample{0xc0000005u, TC("exit -1073741819")}, ExitExample{0xffffffffu, TC("exit -1")}})
	{
		firstFailure.exitCode = example.code;
		TooltipReport signedReport; v.BuildErrorTooltip(signedReport);
		Check(signedReport.rows[signedReport.errorGroups[0].firstRow + 1].label.find(example.expected) != TString::npos, "error notes display signed 32-bit exit codes");
		Check(firstFailure.exitCode == example.code, "formatting does not mutate raw trace exit codes");
	}
	firstFailure.exitCode = originalCode;
	Check(!v.m_tooltipSourceLinks.empty(), "visible source rows expose clickable rectangles");
	POINT point{v.m_tooltipSourceLinks[0].rect.left + 1, v.m_tooltipSourceLinks[0].rect.top + 1};
	Check(!v.GetTooltipSourceLink(point), "hover-only tooltip cannot launch a file");
	v.m_selectionPinned = true; v.m_tooltipAnchor = {180, 12}; v.PaintErrorTooltip(context);
	point = {v.m_tooltipSourceLinks[0].rect.left + 1, v.m_tooltipSourceLinks[0].rect.top + 1};
	int measurements = context.measurements;
	Check(v.HandlePinnedTooltipClick(point) && v.opened == 1 && v.target.line == 42 && v.target.column == 7 && v.m_selectionPinned, "pinned link dispatches exact location without dismissing tooltip");
	v.openResult = false; Check(v.HandlePinnedTooltipClick(point) && !v.m_tooltipActionStatus.empty(), "failed opening has visible feedback");
	Check(v.HandlePinnedTooltipClick({v.m_tooltipBounds.right - 2, v.m_tooltipBounds.top + 2}) && v.m_selectionPinned, "blank interior keeps tooltip pinned");
	Check(!v.HandlePinnedTooltipClick({-1, -1}), "outside click can dismiss");
	v.m_tooltipScroll = 90; v.PaintErrorTooltip(context);
	Check(context.measurements == measurements, "warm error tooltip scroll does not remeasure or reparse");
	for (auto& link : v.m_tooltipSourceLinks) Check(link.rect.top >= v.m_tooltipBounds.top && link.rect.bottom <= v.m_tooltipBounds.bottom, "scrolled link hit areas are clipped to the visible card");
	context.size.cy = 160;
	v.m_tooltipScroll = report.errorGroups[1].top + 3;
	context.painted.clear(); v.PaintErrorTooltip(context);
	Check(context.measurements == measurements, "error block scrolling and height changes use cached layout");
	paintedGroups = 0;
	for (auto& fill : context.painted)
		if (fill.brush == v.m_errorGroupBrush)
		{
			Check(fill.rect.top >= v.m_tooltipBounds.top + 12 && fill.rect.bottom <= v.m_tooltipBounds.bottom - 12 - v.m_tooltipFont.height - 7, "error backgrounds stay clipped away from card padding and footer");
			++paintedGroups;
		}
	Check(paintedGroups > 0, "partially visible error blocks retain the same red fill after scrolling");
	context.size.cy = 700; v.m_tooltipScroll = 0;
	context.size.cx = 240; v.PaintErrorTooltip(context);
	Check(v.m_errorReport.layoutWidth <= 224, "long source paths wrap in narrow panels");
	context.size.cx = 1100;
	TooltipReport wide; wide.diagnosticLayout = true;
	const auto diagnostic = TCV("UbaObjTool - Unknown object file format (Size 38867). Maybe msvc FE IL? (D:\\build\\++Fortnite\\Sync\\Engine\\Plugins\\Media\\AndroidMedia\\Intermediate\\Build\\Win64\\x64\\UnrealEditor\\Development\\AndroidMediaEditor\\Module.AndroidMediaEditor.cpp.obj)");
	wide.Add(TooltipReport::Text, diagnostic);
	v.PaintTooltipReport(context, wide);
	Check(wide.layoutWidth >= 760 && wide.layoutWidth <= 1084, "diagnostic tooltip uses a wider but viewport-bounded card");
	Check(wide.layoutRows[0].label.size() > 1 && (wide.layoutRows[0].label[0].back() == '\\' || wide.layoutRows[0].label[0].back() == ' '), "long diagnostics prefer directory/word boundaries over broken words");
	TString restored; for (auto& part : wide.layoutRows[0].label) restored += part;
	Check(ToView(restored).Equals(diagnostic), "wrapping preserves every diagnostic character");
	int cachedMeasurements = context.measurements; v.PaintTooltipReport(context, wide);
	Check(context.measurements == cachedMeasurements, "wider wrapping is cached, not repeated per frame");
	TooltipReport compact; compact.Add(TooltipReport::Text, diagnostic); v.PaintTooltipReport(context, compact);
	Check(compact.layoutWidth < wide.layoutWidth, "process/session statistics retain their compact sizing");
	auto& location = trace.failedProcesses[0];
	auto& failed = trace.sessions[location.sessionIndex].processors[location.processorIndex].processes[location.processIndex];
	failed.logLines[0].text.assign(diagnostic.data, diagnostic.count);
	TooltipReport split; v.BuildErrorTooltip(split);
	bool separated = false;
	for (size_t i = 1; i < split.rows.size(); ++i)
		if (split.rows[i].kind == TooltipReport::SourceLink && ToView(split.rows[i].label).StartsWith(TCV("(D:\\build\\")))
		{
			TString combined = split.rows[i - 1].label + split.rows[i].label;
			Check(ToView(combined).Equals(diagnostic), "message/path separation retains original diagnostic verbatim");
			separated = true;
		}
	Check(separated, "object-file paths get a separate clickable row without needing a local file");
	v.PaintTooltipReport(context, split);
	Check(split.layoutWidth >= 760, "separated diagnostic paths still contribute to the wider card size");
	context.size.cx = 2000; v.PaintTooltipReport(context, split);
	Check(split.layoutWidth > 1000 && split.layoutWidth <= 1984, "long errors use extra room in wide windows");
	v.m_selectionPinned = true; context.size.cx = 600; v.PaintTooltipReport(context, split);
	Check(!v.m_tooltipTextRuns.empty() && v.m_tooltipSourceLinks.size() > 1, "pinned diagnostics have selectable runs and wrapped links");
	auto run = v.m_tooltipTextRuns[0];
	POINT begin{run.rect.left + 7, run.rect.top + 2}, end{run.rect.left + 4 * 7, run.rect.top + 2};
	int beforeOpen = v.opened;
	Check(v.BeginTooltipSelection(begin) && v.UpdateTooltipInteraction(end) && v.EndTooltipSelection(end), "drag selects tooltip text");
	Check(v.GetTooltipCopyText() == TString(run.text.data + 1, 3) && v.opened == beforeOpen, "selected characters copy exactly without opening a path");
	v.PaintTooltipReport(context, split);
	int selectionMeasurements = context.measurements;
	v.PaintTooltipReport(context, split);
	Check(context.measurements == selectionMeasurements, "warm selection highlighting reuses measured caret widths");
	Check(v.BeginTooltipSelection(end) && v.UpdateTooltipInteraction(begin) && v.EndTooltipSelection(begin), "reverse drag selects text");
	Check(v.GetTooltipCopyText() == TString(run.text.data + 1, 3), "reverse selection copies in document order");
	Check(v.SelectAllTooltipText() && v.GetTooltipCopyText() == split.copyText, "select-all and copy retain the full report including offscreen rows");
	Check(v.GetTooltipCopyText().find(TC("Module.AndroidMediaEditor.cpp.obj)")) != TString::npos, "copy has no visual line breaks inserted into paths");
	v.m_tooltipSelectionStart = v.m_tooltipSelectionEnd = 0;
	v.m_tooltipScroll = 0; v.PaintTooltipReport(context, split);
	POINT linkPoint{v.m_tooltipSourceLinks[0].rect.left + 5, v.m_tooltipSourceLinks[0].rect.top + 2};
	Check(v.UpdateTooltipInteraction(linkPoint) && v.m_tooltipHoveredSource, "hover identifies paths independently of filesystem existence");
	context.lines = 0; v.PaintTooltipReport(context, split); int hoveredLines = context.lines;
	v.UpdateTooltipInteraction({-1, -1}); context.lines = 0; v.PaintTooltipReport(context, split);
	Check(hoveredLines > context.lines, "links underline only while hovered");
	v.BeginTooltipSelection(linkPoint); v.EndTooltipSelection(linkPoint);
	Check(v.opened == beforeOpen + 1 && v.target.path.find(TC(".obj")) != TString::npos, "plain click offers a missing object path to the opener");
	v.BeginTooltipSelection(linkPoint);
	POINT dragEnd{linkPoint.x + 70, linkPoint.y}; v.UpdateTooltipInteraction(dragEnd); v.EndTooltipSelection(dragEnd);
	Check(v.opened == beforeOpen + 1 && !v.GetTooltipCopyText().empty(), "dragging a hyperlink selects it without opening it");
	const auto includeLine = TCV("In file included from D:/devel/fn/Engine/Source/Runtime/Core/Private/ProfilingDebugging/MemoryTrace.cpp:25:");
	failed.logLines[0].text = TC("In file included from D:/devel/fn/Engine/Source/Runtime/Core/Private/ProfilingDebugging/MemoryTrace.cpp:25:\nRuntime/TraceLog/Public\\Trace/Detail/Important/ImportantLogScope.inl:248:49: error: unknown type name 'AnsiString'; did you mean 'FAnsiString'?\n 248 | struct FImportantLogScope::FFieldSet<FieldMeta, AnsiString>\n     |                                                 ^~~~~~~~~~\n     |                                                 FAnsiString\nRuntime/Core/Public\\Containers/ContainersFwd.h:24:7: note: 'FAnsiString' declared here\n  24 | class FAnsiString;\n     |       ^");
	TooltipReport includeReport; v.BuildErrorTooltip(includeReport);
	Check(includeReport.rows[3].kind == TooltipReport::SourceLink && ToView(includeReport.rows[3].label).Equals(includeLine), "include-stack link retains the original context line");
	Check(includeReport.rows[3].source.path == TC("D:/devel/fn/Engine/Source/Runtime/Core/Private/ProfilingDebugging/MemoryTrace.cpp") && includeReport.rows[3].source.line == 25, "include-stack link opens the actual filename at line 25");
	v.m_tooltipScroll = 0; v.PaintTooltipReport(context, includeReport);
	Check(includeReport.copyText.find(includeLine.data) != TString::npos && includeReport.copyText.find(TC("FFieldSet<FieldMeta, AnsiString>")) != TString::npos, "copy preserves include context and source excerpts");
	Check(!v.m_tooltipSourceLinks.empty() && v.m_tooltipSourceLinks[0].source == &includeReport.rows[3].source, "wrapped include line exposes clickable regions");
	linkPoint = {v.m_tooltipSourceLinks[0].rect.left + 5, v.m_tooltipSourceLinks[0].rect.top + 2};
	v.UpdateTooltipInteraction(linkPoint);
	Check(v.m_tooltipHoveredSource == &includeReport.rows[3].source, "include-stack link supports hover underlining and copy-path context");
	beforeOpen = v.opened; v.BeginTooltipSelection(linkPoint); v.EndTooltipSelection(linkPoint);
	Check(v.opened == beforeOpen + 1 && v.target.path == includeReport.rows[3].source.path && v.target.line == 25 && !v.target.column, "click dispatch strips include prose and passes the exact file and line");
	v.SelectAllTooltipText();
	Check(v.GetTooltipCopyText() == includeReport.copyText, "include-stack links remain selectable and copyable");
	trace.failedProcesses.clear();
	v.m_tooltipSelectionStart = v.m_tooltipSelectionEnd = 0; v.PaintErrorTooltip(context);
	Check(v.m_errorReport.rows.size() == 2 && v.m_errorReport.rows[1].label.find(TC("no matching")) != TString::npos, "count-only traces do not fabricate errors");
	Check(v.m_errorReport.errorGroups.empty(), "count-only reports do not invent error blocks");
	v.Reset(); reader.Reset(trace);
	Check(!v.m_errorsSelected && v.m_errorReport.rows.empty() && trace.failedProcesses.empty() && v.m_tooltipSourceLinks.empty(), "seek/new trace clears failure index, selection, report and links");
	if (argc > 1)
	{
		v.m_fileName.Append(argv[1]);
		Check(v.NewTrace(0, false), "open supplied real trace");
		u32 sessionErrors = 0; for (auto& session : trace.sessions) sessionErrors += session.processErrorCount;
		Check(sessionErrors == trace.failedProcesses.size(), "real-trace session counters match the filtered failure index");
		bool errors = trace.progressErrorCount != 0;
		Check(v.m_selectionPinned == errors && v.m_errorsSelected == errors, "failed recording auto-opens on load, successful recording does not");
		v.PaintErrorTooltip(context);
		for (size_t i = 0; i < v.m_errorReport.rows.size(); ++i)
		{
			TString original; for (auto& part : v.m_errorReport.layoutRows[i].label) original += part;
			Check(original == v.m_errorReport.rows[i].label, "real trace diagnostic rows survive wrapping intact");
		}
		v.m_selectionPinned = false; v.Unselect(); v.UpdateTrace();
		Check(!v.m_errorsSelected, "real trace popup stays dismissed after updates");
		Check(v.Seek(0) && !v.m_errorsSelected && v.m_firstErrorObserved == errors, "seek backwards preserves once-per-build latch");
		Check(v.NewTrace(0, false) && v.m_selectionPinned == errors, "explicitly reopening/restarting a trace rearms automatic display");
		v.m_config.AutoShowFirstError = false;
		Check(v.NewTrace(0, false) && !v.m_selectionPinned && !v.m_errorsSelected, "disabled option suppresses popup when loading a failed recording");
	}
	puts("PASS: per-session error counts on collapsed headers, unnumbered/padded/uniform red error blocks, neutral gutters, signed exits, clipped cached backgrounds, diagnostic paths/safety, helper fields, failures/reuse/reconnect, header hit targets, pin/link dispatch, wide wrapping/cache, selection/copy/hover/click-vs-drag, first-error popup/default/disable/dismiss/seek/reload");
	return 0;
}
