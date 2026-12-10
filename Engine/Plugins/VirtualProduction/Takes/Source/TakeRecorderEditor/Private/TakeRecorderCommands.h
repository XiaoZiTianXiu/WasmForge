// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

class FTakeRecorderCommands : public TCommands<FTakeRecorderCommands>
{
public:
	FTakeRecorderCommands();

	TSharedPtr<FUICommandInfo> StartRecording;
	TSharedPtr<FUICommandInfo> StopRecording;

	TSharedPtr<FUICommandInfo> ClearRecordingIntegrityData;

	/** Initialize commands */
	virtual void RegisterCommands() override;
};
