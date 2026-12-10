// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FDataLinkGraphCommands : public TCommands<FDataLinkGraphCommands>
{
public:
	FDataLinkGraphCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	TSharedPtr<FUICommandInfo> Compile;

	TSharedPtr<FUICommandInfo> RunPreview;

	TSharedPtr<FUICommandInfo> StopPreview;

	TSharedPtr<FUICommandInfo> ClearPreviewOutput;

	TSharedPtr<FUICommandInfo> ClearPreviewCache;
};
