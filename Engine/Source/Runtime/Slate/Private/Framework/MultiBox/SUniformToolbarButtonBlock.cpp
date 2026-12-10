// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/MultiBox/SUniformToolbarButtonBlock.h"

FUniformToolbarButtonBlock::FUniformToolbarButtonBlock(FButtonArgs ButtonArgs) :
	FToolBarButtonBlock(ButtonArgs)
{
}

TSharedRef< class IMultiBlockBaseWidget > FUniformToolbarButtonBlock::ConstructWidget() const
{
	return SNew( SUniformToolbarButtonBlock )
		.LabelVisibility(EVisibility::Visible)
		.IsFocusable(GetIsFocusable())
		.ForceSmallIcons(true)
		.TutorialHighlightName(GetTutorialHighlightName())
		.Cursor(EMouseCursor::Default);
}