// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FOptimusEditorGraphCommands :
	public TCommands<FOptimusEditorGraphCommands>
{
public:
	FOptimusEditorGraphCommands();
	
	// TCommands<> overrides
	void RegisterCommands() override;
	
	TSharedPtr<FUICommandInfo> ConvertToKernelFunction;
	TSharedPtr<FUICommandInfo> ConvertFromKernelFunction;

	TSharedPtr<FUICommandInfo> CollapseNodesToFunction;
	TSharedPtr<FUICommandInfo> CollapseNodesToSubGraph;
	TSharedPtr<FUICommandInfo> ExpandCollapsedNode;
	
	TSharedPtr<FUICommandInfo> ConvertToFunction;
	TSharedPtr<FUICommandInfo> ConvertToSubGraph;

	TSharedPtr<FUICommandInfo> FindInDeformer;
};
