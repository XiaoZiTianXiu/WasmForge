// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/SCustomizableObjectEditorTransformViewportToolbar.h"

#include "Framework/Commands/UICommandList.h"
#include "MuCOE/CustomizableObjectEditorViewportLODCommands.h"

#define LOCTEXT_NAMESPACE "SCustomizableObjectEditorTransformViewportToolbar"

void SCustomizableObjectEditorTransformViewportToolbar::Construct( const FArguments& InArgs )
{
	Viewport = InArgs._Viewport;
	ViewportTapBody = InArgs._ViewportTapBody;

	const FCustomizableObjectEditorViewportLODCommands& ViewportLODMenuCommands = FCustomizableObjectEditorViewportLODCommands::Get();
	UICommandList = MakeShareable(new FUICommandList);

	SViewportToolBar::Construct(SViewportToolBar::FArguments());
}

#undef LOCTEXT_NAMESPACE 
