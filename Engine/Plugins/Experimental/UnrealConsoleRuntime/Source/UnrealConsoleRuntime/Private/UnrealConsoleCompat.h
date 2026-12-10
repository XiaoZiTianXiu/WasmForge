// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9 compat layer for Unreal Console.
// UC's files are UE6 code; on 5.9 they build against Release-5.8's engine until the engine layers they need land.
// Each macro defaults to what the tree provides, so a layer whose engine part has not landed compiles out cleanly and lanes
// can merge in any order. Remove a macro once its layer is in.

#pragma once

// UE6's ToolsetCore (IToolsetProvider) and ToolsetRegistryEditor modules: set by UnrealConsoleRuntime.Build.cs from the
// tree (the AI stack brings them at the UE6 pin). 0 = 5.8's single ToolsetRegistry module and 5.8's MCP server API
// (FModelContextProtocolServer::IsServerRunning(), no GetPort()).
#ifndef UC_WITH_TOOLSETCORE
	#define UC_WITH_TOOLSETCORE 0
#endif

// UWorld::CreateWorld's sixth parameter: ERHIFeatureLevel::Type in 5.8, EShaderPlatform in UE6.
#ifndef UE59_COMPAT_CREATEWORLD_FEATURELEVEL
	#define UE59_COMPAT_CREATEWORLD_FEATURELEVEL 1
#endif

// UE6's editor-provider interfaces (IEditorSelectionProvider and the rest, UE6 55522778/55615820): 5.8 has none, so the
// minimal engine registers nothing (UE6's EditorProviderRegistration/UnrealEdEditorProviders are not ported).
#ifndef UC_WITH_EDITOR_PROVIDERS
	#define UC_WITH_EDITOR_PROVIDERS 0
#endif

// IPythonScriptPlugin::OnResolveMissingUnrealName: set by UnrealConsoleRuntime.Build.cs when the tree's
// PythonScriptPlugin has it.
#ifndef UC_WITH_PY_RESOLVER
	#define UC_WITH_PY_RESOLVER 0
#endif

// Rendering on demand needs late shader registration in RenderCore: set by UnrealConsoleRuntime.Build.cs when
// RenderCore/Private/LateShaderRegistration.h exists. 0 = EnsureRendering reports it unavailable.
#ifndef UC_WITH_RENDERING
	#define UC_WITH_RENDERING 0
#endif

// IPythonScriptPlugin::ReportUnresolvedMakeBreakFunctions: set by UnrealConsoleRuntime.Build.cs from the tree.
#ifndef UC_WITH_PY_MAKEBREAK_REPORT
	#define UC_WITH_PY_MAKEBREAK_REPORT 0
#endif
