// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaMaskEditorStyle.h"
#include "Framework/Commands/Commands.h"

#define LOCTEXT_NAMESPACE "AvaMaskEditorCommands"

class FAvaMaskEditorCommands : public TCommands<FAvaMaskEditorCommands>
{
public:
	FAvaMaskEditorCommands()
		: TCommands<FAvaMaskEditorCommands>(
			TEXT("AvaMaskEditor"),
			LOCTEXT("MotionDesignMaskEditor", "Motion Design Masking"),
			NAME_None,
			FAvaMaskEditorStyle::Get().GetStyleSetName())
	{
	}

	virtual void RegisterCommands() override;

public:
	TSharedPtr<FUICommandInfo> ShowVisualizeMasks;
	TSharedPtr<FUICommandInfo> ToggleMaskMode;
	TSharedPtr<FUICommandInfo> ToggleShowAllMasks;
	TSharedPtr<FUICommandInfo> ToggleIsolateMask;
	TSharedPtr<FUICommandInfo> ToggleEnableMask;
};

#undef LOCTEXT_NAMESPACE
