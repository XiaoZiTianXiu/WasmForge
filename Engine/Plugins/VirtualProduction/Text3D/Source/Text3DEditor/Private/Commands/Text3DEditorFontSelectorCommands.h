// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

class FText3DEditorFontSelectorCommands : public TCommands<FText3DEditorFontSelectorCommands>
{
public:
	FText3DEditorFontSelectorCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	TSharedPtr<FUICommandInfo> ShowMonospacedFonts;
	TSharedPtr<FUICommandInfo> ShowBoldFonts;
	TSharedPtr<FUICommandInfo> ShowItalicFonts;
};
