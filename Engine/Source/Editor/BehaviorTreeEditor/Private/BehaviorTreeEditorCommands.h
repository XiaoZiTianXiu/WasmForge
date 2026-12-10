// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Templates/SharedPointer.h"

class FUICommandInfo;

class FBTCommonCommands : public TCommands<FBTCommonCommands>
{
public:
	FBTCommonCommands();

	TSharedPtr<FUICommandInfo> SearchBT;
	TSharedPtr<FUICommandInfo> NewBlackboard;

	/** Initialize commands */
	virtual void RegisterCommands() override;
};

class FBTDebuggerCommands : public TCommands<FBTDebuggerCommands>
{
public:
	FBTDebuggerCommands();

	TSharedPtr<FUICommandInfo> BackInto;
	TSharedPtr<FUICommandInfo> BackOver;
	TSharedPtr<FUICommandInfo> ForwardInto;
	TSharedPtr<FUICommandInfo> ForwardOver;
	TSharedPtr<FUICommandInfo> StepOut;
	TSharedPtr<FUICommandInfo> OpenParentTree;
	TSharedPtr<FUICommandInfo> OpenSubtree;

	TSharedPtr<FUICommandInfo> PausePlaySession;
	TSharedPtr<FUICommandInfo> ResumePlaySession;
	TSharedPtr<FUICommandInfo> StopPlaySession;

	TSharedPtr<FUICommandInfo> CurrentValues;
	TSharedPtr<FUICommandInfo> SavedValues;

	/** Initialize commands */
	virtual void RegisterCommands() override;
};

class FBTBlackboardCommands : public TCommands<FBTBlackboardCommands>
{
public:
	FBTBlackboardCommands();

	TSharedPtr<FUICommandInfo> DeleteEntry;

	/** Initialize commands */
	virtual void RegisterCommands() override;
};
