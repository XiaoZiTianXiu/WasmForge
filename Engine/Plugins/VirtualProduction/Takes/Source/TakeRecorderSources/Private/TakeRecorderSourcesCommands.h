// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

class FTakeRecorderSourcesCommands : public TCommands<FTakeRecorderSourcesCommands>
{
public:
	FTakeRecorderSourcesCommands();

	TSharedPtr<FUICommandInfo> RecordSelectedActors;

	/** Initialize commands */
	virtual void RegisterCommands() override;
};
