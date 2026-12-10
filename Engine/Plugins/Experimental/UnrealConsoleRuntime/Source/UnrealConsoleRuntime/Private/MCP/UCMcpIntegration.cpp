// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UCMcpIntegration.h"

#include "UnrealConsole.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

namespace UE::UnrealConsole::MCP
{
	bool RegisterToolsetClass(UClass* ToolsetClass)
	{
		if (!ToolsetClass)
		{
			UE_LOGF(LogUnrealConsole, Warning, "UnrealConsole MCP: null toolset class");
			return false;
		}
		if (!UToolsetRegistry::IsAvailable())
		{
			UE_LOGF(LogUnrealConsole, Warning,
				"UnrealConsole MCP: RegisterToolsetClass called before the ToolsetRegistry module is available");
			return false;
		}

		// A toolset plugin's module may already have registered its own classes from StartupModule
		// (the ToolsetRegistry self-registration path). Skip those so the discovery scan stays
		// idempotent and doesn't trip the registry's "already registered" warning; the scan still
		// covers classes whose module didn't self-register — including UnrealConsole's own toolsets.
		if (UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass))
		{
			return true;
		}

		// Delegate to the sanctioned public entry point. It bakes the toolset's manifest entry
		// from UFunction metadata (editor builds, which is what UnrealConsole is) or loads the
		// pre-baked manifest (cooked), constructs the FFunctionLibraryToolset, skips toolsets with
		// no AICallable tools, and registers with the process-wide FToolsetRegistry.
		UToolsetRegistry::RegisterToolsetClass(ToolsetClass);

		const bool bRegistered = UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass);
		if (bRegistered)
		{
			UE_LOGF(LogUnrealConsole, Display, "UnrealConsole MCP: registered toolset '%ls'", *ToolsetClass->GetName());
		}
		return bRegistered;
	}
}
