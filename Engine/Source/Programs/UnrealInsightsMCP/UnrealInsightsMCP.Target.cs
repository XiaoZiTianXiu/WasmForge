// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.Collections.Generic;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class UnrealInsightsMCPTarget : TargetRules
{
	public UnrealInsightsMCPTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Program;
		LaunchModuleName = "UnrealInsightsMCP";
		LinkType = TargetLinkType.Monolithic;

		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;

		// This app is a console application, not a Windows app (sets entry point to main(), instead of WinMain())
		bIsBuildingConsoleApplication = true;

		// Lean and mean
		bBuildDeveloperTools = false;

		bBuildWithEditorOnlyData = false;

		// stdout carries JSON-RPC (the single-process server) and JSONL/CSV records (the CLI). Once GEngineLoop.PreInit has
		// run (the daemon), the engine's feedback context would mirror Display/Warning/Error log lines onto stdout.
		bAllowEngineStdioOutput = false;

		// Currently this app is not linking against the engine, so we'll compile out references from Core to the rest of the engine
		bCompileAgainstEngine = false;
		// The daemon's GEngineLoop.PreInit initializes UObjects, which MessageBus needs (the live trace tools).
		bCompileAgainstCoreUObject = true;
		bCompileAgainstApplicationCore = false;
		bCompileICU = false;

		// The task graph spawns workers per core and allocates their work queues up front. On a 64-core workstation that
		// was most of the server's idle memory: 109 MB in the single-process server, 207 MB in the daemon, whose
		// GEngineLoop.PreInit also sizes thread pools by core. The server needs few workers (trace analysis runs on one
		// thread, a memory query on one task), and with 8 it idles at 36 and 51 MB, with trace_open and the memory
		// queries as fast as before.
		GlobalDefinitions.Add("UE_TASKGRAPH_THREAD_LIMIT=8");

		bEnableTrace = false; // UE_TRACE_ENABLED
		GlobalDefinitions.Add("CPUPROFILERTRACE_ENABLED=0");
		GlobalDefinitions.Add("GPUPROFILERTRACE_ENABLED=0");
		GlobalDefinitions.Add("LOADTIMEPROFILERTRACE_ENABLED=0");
		GlobalDefinitions.Add("STATSTRACE_ENABLED=0");
		GlobalDefinitions.Add("COUNTERSTRACE_ENABLED=0");
		GlobalDefinitions.Add("LOGTRACE_ENABLED=0");
		GlobalDefinitions.Add("MISCTRACE_ENABLED=0");
		GlobalDefinitions.Add("UE_TASK_TRACE_ENABLED=0");
		GlobalDefinitions.Add("UE_NET_TRACE_ENABLED=0");
		GlobalDefinitions.Add("UE_MEMORY_TAGS_TRACE_ENABLED=0");
		GlobalDefinitions.Add("UE_MEMORY_TRACE_ENABLED=0");
		GlobalDefinitions.Add("UE_CALLSTACK_TRACE_ENABLED=0");

		// see Engine\Source\Developer\TraceAnalysis\Public\TraceAnalysisDebug.h
		GlobalDefinitions.Add("UE_TRACE_ANALYSIS_DEBUG_API=0");
		GlobalDefinitions.Add("UE_TRACE_ANALYSIS_DEBUG=0");
		GlobalDefinitions.Add("UE_TRACE_ANALYSIS_DEBUG_LOG_IMPL=1");
		GlobalDefinitions.Add("UE_TRACE_ANALYSIS_DEBUG_LEVEL=2");
	}
}
