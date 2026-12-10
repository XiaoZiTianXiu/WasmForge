// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Tools/InteractiveToolsCommands.h"

class FMetaHumanCharacterPaletteEditorCommands : public TCommands<FMetaHumanCharacterPaletteEditorCommands>
{
public:
	FMetaHumanCharacterPaletteEditorCommands();

	virtual void RegisterCommands() override;

public:
	TSharedPtr<FUICommandInfo> Apply;
	TSharedPtr<FUICommandInfo> AutoApplyInstanceEdits;
	TSharedPtr<FUICommandInfo> RebuildProduction;
	TSharedPtr<FUICommandInfo> AutoBuildPreview;
	TSharedPtr<FUICommandInfo> BuildAllItemsOnEdit;
	TSharedPtr<FUICommandInfo> ClearBuildCache;
};

