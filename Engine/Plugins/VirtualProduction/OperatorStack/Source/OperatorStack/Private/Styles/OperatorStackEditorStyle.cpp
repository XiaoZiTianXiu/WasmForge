// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Styles/OperatorStackEditorStyle.h"
#include "Misc/Paths.h"
#include "Styling/StyleColors.h"
#include "Styling/SlateTypes.h"
#include "Styling/SlateStyleRegistry.h"

FOperatorStackEditorStyle::FOperatorStackEditorStyle()
	: FSlateStyleSet(TEXT("OperatorStackEditor"))
{
	const FLinearColor BackgroundColor = COLOR("#1A1A1AFF");
	
	Set("HoverColor", COLOR("#808080FF"));
	Set("PropertiesBackgroundColor", COLOR("#1A1A1AFF"));
	Set("BackgroundColor", BackgroundColor);
	Set("ForegroundColor", COLOR("#242424FF"));
	
	const FTableViewStyle DefaultTreeViewStyle = FTableViewStyle()
		.SetBackgroundBrush(FSlateColorBrush(BackgroundColor));
	
	Set("ListViewStyle", DefaultTreeViewStyle);
	
	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FOperatorStackEditorStyle::~FOperatorStackEditorStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}