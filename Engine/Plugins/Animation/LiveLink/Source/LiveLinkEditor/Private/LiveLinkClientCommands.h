// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FLiveLinkClientCommands : public TCommands<FLiveLinkClientCommands>
{
public:
	FLiveLinkClientCommands();

	TSharedPtr<FUICommandInfo> RemoveSource;
	TSharedPtr<FUICommandInfo> RemoveAllSources;
	TSharedPtr<FUICommandInfo> RemoveSubject;
	TSharedPtr<FUICommandInfo> PauseSubject;
	TSharedPtr<FUICommandInfo> RemoveDevice;

	/** Initialize commands */
	virtual void RegisterCommands() override;
};
