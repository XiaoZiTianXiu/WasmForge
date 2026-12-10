// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelessToolsStyle.h"

#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"
#include "Styling/ToolBarStyle.h"

/**
 * Required by SlateStyleMacros (IMAGE_BRUSH_SVG / RootToContentDir resolution).
 */
#define RootToContentDir StyleSet->RootToContentDir

TSharedPtr<FSlateStyleSet> FModelessToolsStyle::StyleSet = nullptr;

FName FModelessToolsStyle::GetStyleSetName()
{
	static const FName Name(TEXT("ModelessToolsStyle"));
	return Name;
}

TSharedPtr<ISlateStyle> FModelessToolsStyle::Get()
{
	if (!StyleSet.IsValid())
	{
		Initialize();
	}
	return StyleSet;
}

const FSlateBrush* FModelessToolsStyle::GetBrush(FName PropertyName, const ANSICHAR* Specifier)
{
	return Get()->GetBrush(PropertyName, Specifier);
}

void FModelessToolsStyle::Initialize()
{
	if (StyleSet.IsValid())
	{
		return;
	}

	StyleSet = MakeShared<FSlateStyleSet>(GetStyleSetName());
	StyleSet->SetParentStyleName("EditorStyle");

	StyleSet->SetContentRoot(FPaths::EngineDir() / TEXT("Source/Editor/Experimental/ModelessTools/Resources"));
	StyleSet->SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Slate"));

	const FVector2D Icon20x20(20.0f, 20.0f);

	/**
	 * Tool-shutdown icons. Duplicated from MeshTerrainModeStyle.cpp:504-506
	 * (ToolShutdown.Accept / ToolShutdown.AcceptDisabled / ToolShutdown.Cancel)
	 * because the plugin's style set is not reachable from engine code.
	 */
	StyleSet->Set("Modeless.ToolShutdown.Accept",
		new IMAGE_BRUSH_SVG("Icons/Check_20", Icon20x20, FStyleColors::Success));
	StyleSet->Set("Modeless.ToolShutdown.AcceptDisabled",
		new IMAGE_BRUSH_SVG("Icons/CheckDisabled_20", Icon20x20, FStyleColors::White));
	StyleSet->Set("Modeless.ToolShutdown.Cancel",
		new IMAGE_BRUSH_SVG("Icons/Close_20", Icon20x20, FStyleColors::Error));

	/**
	 * Opaque rounded overlay brush for the QS-bar background. Duplicated
	 * from MeshTerrainModeStyle.cpp:790-791 (MeshTerrainMode.OpaqueOverlayBrush).
	 * Replaces the translucent stock EditorViewport.OverlayBrush so the QS
	 * bar reads as a solid panel.
	 */
	StyleSet->Set("Modeless.OpaqueOverlayBrush",
		new FSlateRoundedBoxBrush(FStyleColors::Panel.GetSpecifiedColor(), 8.0, FColor(85, 85, 85), 1.0));

	/**
	 * Combo button with smaller R/L margins for the Falloff QS combo.
	 * Duplicated from MeshTerrainModeStyle.cpp:662-668
	 * (QuickProperties.SmallMarginComboButton).
	 */
	{
		FComboButtonStyle SmallMarginComboButton =
			FComboButtonStyle(FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton"));
		SmallMarginComboButton.ButtonStyle.NormalPadding.Left = 4.f;
		SmallMarginComboButton.ButtonStyle.NormalPadding.Right = 0.f;
		SmallMarginComboButton.ButtonStyle.PressedPadding.Left = 4.f;
		SmallMarginComboButton.ButtonStyle.PressedPadding.Right = 0.f;
		StyleSet->Set("Modeless.QuickProperties.SmallMarginComboButton", SmallMarginComboButton);
	}

	/**
	 * Icon-highlight-only checkbox style for QS-bar gizmo toggles, mirroring
	 * MeshTerrainMode's QuickSettingsToggleButton. The checked state clears the
	 * background image and routes the AccentBlue highlight through the
	 * foreground color so SImage with UseForeground() tints the icon, not the
	 * button surface.
	 */
	{
		FCheckBoxStyle ToggleButton = FAppStyle::Get().GetWidgetStyle<FCheckBoxStyle>("ToggleButtonCheckbox");
		ToggleButton.SetCheckedImage(FSlateNoResource());
		ToggleButton.SetCheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::Dropdown, 4.0f));
		ToggleButton.SetCheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, 4.0f));
		ToggleButton.SetUncheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, 4.0f));
		ToggleButton.SetForegroundColor(FStyleColors::Foreground);
		ToggleButton.SetHoveredForegroundColor(FStyleColors::ForegroundHover);
		ToggleButton.SetPressedForegroundColor(FStyleColors::Foreground);
		ToggleButton.SetCheckedForegroundColor(FStyleColors::AccentBlue);
		ToggleButton.SetCheckedHoveredForegroundColor(FStyleColors::AccentBlue);
		ToggleButton.SetCheckedPressedForegroundColor(FStyleColors::AccentBlue);
		StyleSet->Set("Modeless.QuickSettingsToggleButton", ToggleButton);
	}

	/**
	 * Pill button style -- the visible-but-restrained chrome with rounded
	 * corners and a hover brightening. Duplicated from
	 * MeshTerrainModeStyle.cpp:827-837 (MeshTerrainMode.DetailsViewToolShutdown).
	 */
	const FToolBarStyle& EditorViewportToolBar =
		FAppStyle::Get().GetWidgetStyle<FToolBarStyle>("EditorViewportToolBar");
	const FButtonStyle ToolShutdownButton = FButtonStyle(EditorViewportToolBar.ButtonStyle)
		.SetNormal(FSlateRoundedBoxBrush(FStyleColors::Dropdown, 4.f, FStyleColors::Panel, 1.0))
		.SetPressed(FSlateRoundedBoxBrush(FStyleColors::Recessed, 4.f, FStyleColors::Panel, 1.0))
		.SetHovered(FSlateRoundedBoxBrush(FStyleColors::Hover, 4.f, FStyleColors::Panel, 1.0))
		.SetDisabled(FSlateRoundedBoxBrush(FStyleColors::Dropdown, 4.f, FStyleColors::Header, 1.0))
		.SetNormalForeground(FStyleColors::Foreground)
		.SetHoveredForeground(FStyleColors::ForegroundHover)
		.SetPressedForeground(FStyleColors::ForegroundHover)
		.SetDisabledForeground(FStyleColors::White);
	StyleSet->Set("Modeless.ToolShutdown.ButtonStyle", ToolShutdownButton);

	FSlateStyleRegistry::RegisterSlateStyle(*StyleSet);
}

void FModelessToolsStyle::Shutdown()
{
	if (!StyleSet.IsValid())
	{
		return;
	}
	FSlateStyleRegistry::UnRegisterSlateStyle(*StyleSet);
	StyleSet.Reset();
}

#undef RootToContentDir
