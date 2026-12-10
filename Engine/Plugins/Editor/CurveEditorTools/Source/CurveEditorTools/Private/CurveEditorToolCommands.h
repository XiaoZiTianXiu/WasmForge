// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/AppStyle.h"
#include "Framework/Commands/Commands.h"

/**
 * Defines commands for the Curve Editor Tools plugin which enables most functionality of the Curve Editor.
 */
class CURVEEDITORTOOLS_API FCurveEditorToolCommands : public TCommands<FCurveEditorToolCommands>
{
public:
	FCurveEditorToolCommands()
		: TCommands<FCurveEditorToolCommands>
		(
			TEXT("CurveEditorTools"),
			NSLOCTEXT("Contexts", "CurveEditorTools", "Curve Editor Tools"),
			NAME_None,
			FAppStyle::GetAppStyleSetName()
		)
	{
	}

	TSharedPtr<FUICommandInfo> SetFocusPlaybackTime;
	TSharedPtr<FUICommandInfo> SetFocusPlaybackRange;
	TSharedPtr<FUICommandInfo> SetFocusSelectionRange;
	TSharedPtr<FUICommandInfo> SetKeysInSelectionRange;
	TSharedPtr<FUICommandInfo> ActivateTransformTool;
	TSharedPtr<FUICommandInfo> ActivateRetimeTool;
	TSharedPtr<FUICommandInfo> ActivateMultiScaleTool;
	TSharedPtr<FUICommandInfo> ActivateLatticeTool;

public:
	virtual void RegisterCommands() override;
};
