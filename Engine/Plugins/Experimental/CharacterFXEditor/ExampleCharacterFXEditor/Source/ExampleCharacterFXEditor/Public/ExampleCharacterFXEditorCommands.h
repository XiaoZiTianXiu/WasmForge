// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseCharacterFXEditorCommands.h"

class FExampleCharacterFXEditorCommands : public TBaseCharacterFXEditorCommands<FExampleCharacterFXEditorCommands>
{
public:

	FExampleCharacterFXEditorCommands();

	// TInteractiveToolCommands<> interface
	virtual void RegisterCommands() override;
	virtual void GetToolDefaultObjectList(TArray<UInteractiveTool*>& ToolCDOs) override {}

public:

	TSharedPtr<FUICommandInfo> OpenCharacterFXEditor;

	const static FString BeginAttributeEditorToolIdentifier;
	TSharedPtr<FUICommandInfo> BeginAttributeEditorTool;
};
