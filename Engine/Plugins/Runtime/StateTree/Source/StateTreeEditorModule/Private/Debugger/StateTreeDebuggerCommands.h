// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_STATETREE_TRACE_DEBUGGER

#include "Framework/Commands/Commands.h"

/**
 * StateTree Debugger command set.
 */
class FStateTreeDebuggerCommands : public TCommands<FStateTreeDebuggerCommands>
{
public:
	FStateTreeDebuggerCommands();

	//~ TCommands<> overrides
	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> StartRecording;
	TSharedPtr<FUICommandInfo> StopRecording;
	TSharedPtr<FUICommandInfo> PreviousFrameWithStateChange;
	TSharedPtr<FUICommandInfo> PreviousFrameWithEvents;
	TSharedPtr<FUICommandInfo> NextFrameWithEvents;
	TSharedPtr<FUICommandInfo> NextFrameWithStateChange;
	TSharedPtr<FUICommandInfo> ResumeDebuggerAnalysis;
	TSharedPtr<FUICommandInfo> ResetTracks;
	TSharedPtr<FUICommandInfo> OpenRewindDebugger;
};

#endif // WITH_STATETREE_TRACE_DEBUGGER