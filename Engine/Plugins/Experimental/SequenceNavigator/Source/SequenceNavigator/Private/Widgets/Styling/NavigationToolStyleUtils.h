// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

struct FButtonStyle;
struct FCheckBoxStyle;
struct FSlateBrush;
struct FSlateColor;
struct FSlateColorBrush;
struct FToolBarStyle;

namespace UE::SequenceNavigator
{

enum class EStyleType
{
	Normal,
	Hovered,
	Pressed,
};

struct FStyleUtils
{
	static const FToolBarStyle& GetSlimToolBarStyle();
	
	static const FSlateBrush& GetBrush(EStyleType InStyleType, bool bIsSelected);
	
	static FSlateColor GetColor(EStyleType InStyleType, bool bIsSelected);
	
	static FSlateColorBrush GetColorBrush(EStyleType InStyleType, bool bIsSelected);
};

const FButtonStyle& GetFilterItemMenuButtonStyle();
const FCheckBoxStyle& GetFilterItemCheckboxStyle();

} // namespace UE::SequenceNavigator
