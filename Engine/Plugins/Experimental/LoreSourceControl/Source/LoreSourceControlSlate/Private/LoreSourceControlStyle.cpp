// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlStyle.h"

#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/StarshipCoreStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/StyleColors.h"

FName FLoreSourceControlBranchHistoryExpanderStyle::StyleName("FLoreSourceControlBranchHistoryExpanderStyle");
TUniquePtr<FLoreSourceControlBranchHistoryExpanderStyle> FLoreSourceControlBranchHistoryExpanderStyle::Inst(nullptr);

const FName& FLoreSourceControlBranchHistoryExpanderStyle::GetStyleSetName() const
{
	return StyleName;
}

const FLoreSourceControlBranchHistoryExpanderStyle& FLoreSourceControlBranchHistoryExpanderStyle::Get()
{
	if (!Inst.IsValid())
	{
		Inst = TUniquePtr<FLoreSourceControlBranchHistoryExpanderStyle>(new FLoreSourceControlBranchHistoryExpanderStyle);
	}
	return *(Inst.Get());
}

void FLoreSourceControlBranchHistoryExpanderStyle::Shutdown()
{
	Inst.Reset();
}

FLoreSourceControlBranchHistoryExpanderStyle::FLoreSourceControlBranchHistoryExpanderStyle()
	: FSlateStyleSet(StyleName)
{
	SetParentStyleName(FCoreStyle::Get().GetStyleSetName());
	SetContentRoot(FPaths::EngineContentDir() / TEXT("Editor/Slate"));
	SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Slate"));

	// The style set takes ownership of brushes passed to Set() and deletes them on destruction, so they must be heap allocated.
	FSlateBrush* ExpandedBrush = new FSlateBrush(*FCoreStyle::Get().GetBrush("TreeArrow_Expanded"));
	ExpandedBrush->TintColor = FStyleColors::Black;
	Set("TreeArrow_Expanded", ExpandedBrush);

	FSlateBrush* CollapsedBrush = new FSlateBrush(*FCoreStyle::Get().GetBrush("TreeArrow_Collapsed"));
	CollapsedBrush->TintColor = FStyleColors::Black;
	Set("TreeArrow_Collapsed", CollapsedBrush);

	FSlateBrush* ExpandedHoveredBrush = new FSlateBrush(*FCoreStyle::Get().GetBrush("TreeArrow_Expanded_Hovered"));
	ExpandedHoveredBrush->TintColor = FStyleColors::AccentBlack;
	Set("TreeArrow_Expanded_Hovered", ExpandedHoveredBrush);

	FSlateBrush* CollapsedHoveredBrush = new FSlateBrush(*FCoreStyle::Get().GetBrush("TreeArrow_Collapsed_Hovered"));
	CollapsedHoveredBrush->TintColor = FStyleColors::AccentBlack;
	Set("TreeArrow_Collapsed_Hovered", CollapsedHoveredBrush);

	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FLoreSourceControlBranchHistoryExpanderStyle::~FLoreSourceControlBranchHistoryExpanderStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}

/******************************************************
 * FLoreSourceControlBranchHistoryStyle
 *****************************************************/

FName FLoreSourceControlBranchHistoryStyle::StyleName("FLoreSourceControlBranchHistoryStyle");
TUniquePtr<FLoreSourceControlBranchHistoryStyle> FLoreSourceControlBranchHistoryStyle::Inst(nullptr);

const FName& FLoreSourceControlBranchHistoryStyle::GetStyleSetName() const
{
	return StyleName;
}

const FLoreSourceControlBranchHistoryStyle& FLoreSourceControlBranchHistoryStyle::Get()
{
	if (!Inst.IsValid())
	{
		Inst = TUniquePtr<FLoreSourceControlBranchHistoryStyle>(new FLoreSourceControlBranchHistoryStyle);
	}
	return *(Inst.Get());
}

void FLoreSourceControlBranchHistoryStyle::Shutdown()
{
	Inst.Reset();
}

FLoreSourceControlBranchHistoryStyle::FLoreSourceControlBranchHistoryStyle()
	: FSlateStyleSet(StyleName)
{
	SetParentStyleName(FCoreStyle::Get().GetStyleSetName());
	
	Set("ExpandedItemBorder", new FSlateRoundedBoxBrush(FStyleColors::Panel, 8.f));

	FTextBlockStyle NormalText = FTextBlockStyle()
		.SetFont(DEFAULT_FONT("Regular", 10))
		.SetColorAndOpacity(FSlateColor::UseForeground())
		.SetShadowOffset(FVector2D::ZeroVector)
		.SetShadowColorAndOpacity(FLinearColor::Black)
		.SetHighlightColor(FLinearColor(0.02f, 0.3f, 0.0f))
		.SetHighlightShape(BOX_BRUSH("Common/TextBlockHighlightShape", FMargin(3.f / 8.f)));

	Set("RichTextBlock.Bold", FTextBlockStyle(NormalText)
		.SetFont(DEFAULT_FONT("Bold", 10)));

	DarkHyperlinkStyle = FCoreStyle::Get().GetWidgetStyle<FHyperlinkStyle>("DarkHyperlink");
	DarkHyperlinkStyle.TextStyle.SetColorAndOpacity(FStyleColors::Black);
	Set("DarkHyperlink", DarkHyperlinkStyle);

	FSlateStyleRegistry::RegisterSlateStyle(*this);
}

FLoreSourceControlBranchHistoryStyle::~FLoreSourceControlBranchHistoryStyle()
{
	FSlateStyleRegistry::UnRegisterSlateStyle(*this);
}