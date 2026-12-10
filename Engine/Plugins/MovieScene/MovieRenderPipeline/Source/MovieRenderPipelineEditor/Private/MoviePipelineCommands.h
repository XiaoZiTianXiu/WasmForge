// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

class FMoviePipelineCommands : public TCommands<FMoviePipelineCommands>
{
public:
	FMoviePipelineCommands();

	TSharedPtr<FUICommandInfo> ResetStatus;

	// Graph commands
	TSharedPtr<FUICommandInfo> ZoomToWindow;
	TSharedPtr<FUICommandInfo> ZoomToSelection;

	/** Initialize commands */
	virtual void RegisterCommands() override;
};
