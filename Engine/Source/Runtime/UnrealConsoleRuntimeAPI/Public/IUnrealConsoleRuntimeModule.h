// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "UnrealConsolePrologue.h"

// Shared implementation of UnrealConsole's plugin-coupled startup tail and run-mode dispatch,
// reused by both UnrealConsole.exe (static link) and UnrealEditor.exe -unrealconsole (runtime DLL).
//
// Lives in the low-tier UnrealConsoleRuntimeAPI module so the Launch module (engine) and the
// UnrealConsoleRuntime plugin can both see it without an engine->plugin reference. Callers reach the
// implementation only through FModuleManager::LoadModulePtr<IUnrealConsoleRuntimeModule> so the
// executable never load-time-links the plugin (or, transitively, the plugins it depends on). The
// low-level engine prologue is assumed to have already run before the module is loaded.
class IUnrealConsoleRuntimeModule : public IModuleInterface
{
public:
	// Finish startup (plugin / MCP / toolset bring-up) and run the requested mode (daemon /
	// interactive / mcp / commandlet). Returns the process exit code.
	//
	// Mode tells the implementation which entry point is driving: EditorHost means the caller
	// (UnrealEditor.exe -unrealconsole) already ran the low-level bring-up before loading this module,
	// so Startup skips it; Standalone means Startup must run the bring-up itself.
	virtual int32 RunConsole(const FString& CmdLine, UE::UnrealConsole::EUnrealConsoleBootMode Mode) = 0;
};
