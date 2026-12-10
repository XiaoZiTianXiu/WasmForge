// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"


/// Optimus editor command set.
class FOptimusEditorCommands :
	public TCommands<FOptimusEditorCommands>
{
public:
	FOptimusEditorCommands();

	// TCommands<> overrides
	void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> Compile;
	TSharedPtr<FUICommandInfo> ZoomToFitGraph;
};