// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "Logging/LogMacros.h"
#include "Misc/DateTime.h"

DECLARE_LOG_CATEGORY_EXTERN(LogInsightsMCP, Log, All);

/** This executable's build, as the server_info tool and -version report it. */
struct FMcpBuildInfo
{
	/** From Build.version: local builds report the changelist they were synced to, also with local edits. */
	uint32 Changelist = 0;
	FString Branch;
	FString Configuration;
	FString ExecutablePath;
	/** UTC; FDateTime::MinValue() if unknown. Tells apart two builds of one changelist. */
	FDateTime ExecutableTime;
	/** What the proxy and the daemon compare (McpHost::ComputeBuildId). */
	FString BuildId;
};

FMcpBuildInfo GetMcpBuildInfo();

/**
 * Writes one diagnostic line to stderr: the MCP client's log in single-process and proxy mode, the
 * daemon log file in daemon mode. Thread-safe. The program has no UE log devices (it never runs PreInit).
 */
void McpLog(const FString& Message);

/** Prefixes every McpLog line with the time and process id; the daemon log is shared by every daemon of the user. */
void SetMcpLogTimestamps(bool bEnable);
