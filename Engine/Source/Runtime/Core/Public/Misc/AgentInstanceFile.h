// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"

/**
 * UE 5.9: the instance registry for every process in agent mode. While the process runs it keeps
 * %LOCALAPPDATA%/UnrealEngine/Instances/<pid>.json: pid, exe, kind, project, engine dir, log and result paths, start time,
 * agent mode, a ready flag and the ports that other code reports (MCP, Unreal Console, ...). Removed at a clean exit; a file
 * whose pid is gone is stale and readers delete it (Engine/Extras/AgentTools/ue_instances.py).
 * Off unless agent mode or -UERunHarness/-ResultFile= set up a run result (Misc/RunResult.h).
 */
namespace UE::AgentInstance
{
	/** True when this process keeps an instance file. */
	CORE_API bool IsEnabled();

	/** Records a port under "ports" (for example "mcp", "unreal_console") and rewrites the file. */
	CORE_API void SetPort(const TCHAR* Name, uint32 Port);

	/** Records a string field (for example "mcp_url") and rewrites the file. Unknown names are kept as given. */
	CORE_API void SetField(const TCHAR* Name, FStringView Value);

	/** The registry folder: %LOCALAPPDATA%/UnrealEngine/Instances (the user settings dir when LOCALAPPDATA is unset). */
	CORE_API FString GetDirectory();

	namespace Private
	{
		/** RunResult's setup calls this once; later calls do nothing. */
		void Initialize(const FString& ResultPath, const TCHAR* CommandLine);
		/** The READY marker. */
		void MarkReady();
		/** Clean exit: remove the file. */
		void Remove();
	}
}
