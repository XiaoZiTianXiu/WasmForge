// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ViewportPanelStyle.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"

TSharedPtr<FSlateStyleSet> FViewportPanelStyle::StyleSet = nullptr;

namespace UE::ViewportPanelStyle::Private
{
	/**
	 * Build the toggle button used for the tab strip (top row of tabs).
	 *
	 * Mirrors SubmodePaletteToggleButton from MeshTerrainModeStyle: derived from
	 * the engine's ToggleButtonCheckbox, sits on a light (Dropdown) background,
	 * uses Hover-over imagery and the AccentBlue checked-pressed treatment so
	 * the active tab visually anchors the panel below.
	 */
	static FCheckBoxStyle MakeTabToggleButtonStyle()
	{
		FCheckBoxStyle Style = FAppStyle::Get().GetWidgetStyle<FCheckBoxStyle>(TEXT("ToggleButtonCheckbox"));
		Style.SetUncheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::Hover, 4.0f));
		Style.SetUncheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::DropdownOutline, 4.0f));
		Style.SetHoveredForegroundColor(FStyleColors::ForegroundHover);
		Style.SetPressedForegroundColor(FStyleColors::ForegroundHover);
		Style.SetCheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Primary, 4.0f));
		return Style;
	}

	/**
	 * Build the toggle button used for individual tool entries in the active tab.
	 *
	 * Mirrors ToolPaletteToggleButton from MeshTerrainModeStyle: lives on a dark
	 * (Panel) background, uses Header/Primary imagery for pressed states.
	 */
	static FCheckBoxStyle MakeToolButtonStyle()
	{
		FCheckBoxStyle Style = FAppStyle::Get().GetWidgetStyle<FCheckBoxStyle>(TEXT("ToggleButtonCheckbox"));
		Style.SetCheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Primary, 4.0f));
		Style.SetUncheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, 4.0f));
		return Style;
	}

	/**
	 * Build the style used for subgroup expand/collapse header rows inside a tab.
	 *
	 * Intentionally plain: no checked-state tint, no selection highlight. The
	 * expand arrow next to the label provides the only visual affordance. Hover
	 * feedback comes from the UncheckedHovered image to keep it interactive-
	 * feeling without making it look like an active tab.
	 */
	static FCheckBoxStyle MakeExpanderHeaderStyle()
	{
		FCheckBoxStyle Style = FAppStyle::Get().GetWidgetStyle<FCheckBoxStyle>(TEXT("ToggleButtonCheckbox"));
		const FSlateBrush NoBrush = FSlateNoResource();
		Style.SetUncheckedImage(NoBrush);
		Style.SetUncheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, 4.0f));
		Style.SetUncheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::Hover, 4.0f));
		Style.SetCheckedImage(NoBrush);
		Style.SetCheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::Header, 4.0f));
		Style.SetCheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::Hover, 4.0f));
		Style.SetForegroundColor(FStyleColors::Foreground);
		Style.SetHoveredForegroundColor(FStyleColors::ForegroundHover);
		Style.SetPressedForegroundColor(FStyleColors::ForegroundHover);
		Style.SetCheckedForegroundColor(FStyleColors::Foreground);
		Style.SetCheckedHoveredForegroundColor(FStyleColors::ForegroundHover);
		Style.SetCheckedPressedForegroundColor(FStyleColors::ForegroundHover);
		return Style;
	}
}

void FViewportPanelStyle::Initialize()
{
	using namespace UE::ViewportPanelStyle::Private;

	if (StyleSet.IsValid())
	{
		return;
	}

	StyleSet = MakeShared<FSlateStyleSet>(GetStyleSetName());

	/**
	 * Lighter brush wraps the tab strip; mirrors
	 * MeshTerrainMode.SubmodePaletteLighterBrush.
	 */
	StyleSet->Set("ViewportPanel.LighterBrush",
		new FSlateRoundedBoxBrush(FStyleColors::Dropdown, 6.0f, FColor(85, 85, 85), 1.0));

	/**
	 * Darker brush wraps the active tool list; mirrors
	 * MeshTerrainMode.SubmodePaletteDarkerBrush.
	 */
	StyleSet->Set("ViewportPanel.DarkerBrush",
		new FSlateRoundedBoxBrush(FStyleColors::Panel, 6.0f, FColor(85, 85, 85), 1.0));

	/**
	 * Flat tinted band used for inner-panel chrome (tool-name header, section
	 * tab strip background, SExpandableArea category header). No rounded
	 * corners, no border, no shadow -- just a color fill that sits flush
	 * inside the outer rounded panel. Reserved for "this band inside a panel"
	 * vs the LighterBrush/DarkerBrush which carry the panel-vs-viewport
	 * chrome (rounding + outline + shadow).
	 */
	StyleSet->Set("ViewportPanel.SectionBandBrush",
		new FSlateColorBrush(FStyleColors::Header));

	/**
	 * Rounded outer-chrome variant of SectionBandBrush. Same Header fill, but
	 * with the 8.0 corner radius + 1px outline that the panel's outer chrome
	 * carries -- used by panel surfaces that want the lighter band running
	 * edge-to-edge to a rounded boundary (so the band reaches the rounded
	 * corner instead of being clipped by an inner flat brush).
	 *
	 * Mesh-terrain analogue: MeshTerrainMode.SectionedDetailsViewHeaderBrush
	 * registered in MeshTerrainModeStyle.cpp around line 822-825.
	 */
	StyleSet->Set("ViewportPanel.RoundedSectionBandBrush",
		new FSlateRoundedBoxBrush(FStyleColors::Header, 8.0f, FColor(85, 85, 85), 1.0));

	StyleSet->Set("ViewportPanel.TabToggleButton", MakeTabToggleButtonStyle());
	StyleSet->Set("ViewportPanel.ToolButton", MakeToolButtonStyle());
	StyleSet->Set("ViewportPanel.ExpanderHeader", MakeExpanderHeaderStyle());

	/**
	 * Separator brush used between palette sections, if/when sub-sections are
	 * introduced inside a single tab. Mirrors ToolPanel.SeparatorBrush.
	 */
	{
		FSlateBrush* SeparatorBrush = new FSlateBrush();
		SeparatorBrush->DrawAs = ESlateBrushDrawType::Box;
		SeparatorBrush->TintColor = FStyleColors::Hover;
		StyleSet->Set("ViewportPanel.SeparatorBrush", SeparatorBrush);
	}

	FSlateStyleRegistry::RegisterSlateStyle(*StyleSet);
}

void FViewportPanelStyle::Shutdown()
{
	if (!StyleSet.IsValid())
	{
		return;
	}
	FSlateStyleRegistry::UnRegisterSlateStyle(*StyleSet);
	StyleSet.Reset();
}

TSharedPtr<ISlateStyle> FViewportPanelStyle::Get()
{
	/**
	 * Lazy-initialize on first widget access to guard against calls that arrive
	 * before StartupModule fires (e.g. a broadcast that reaches a consumer
	 * widget during early editor startup before this module has loaded).
	 * Initialize() is idempotent, so double-calling is safe.
	 */
	if (!StyleSet.IsValid())
	{
		Initialize();
	}
	return StyleSet;
}

FName FViewportPanelStyle::GetStyleSetName()
{
	static const FName Name(TEXT("ViewportPanelStyle"));
	return Name;
}
