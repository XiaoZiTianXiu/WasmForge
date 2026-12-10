// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveEditorExtension.h"
#include "EaseCurveStyle.h"
#include "EaseCurveTool.h"
#include "EaseCurveToolExtender.h"
#include "EaseCurveToolSettings.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/MultiBox/MultiBoxExtender.h"
#include "Menus/CurveEditorToolBarMenu.h"

#define LOCTEXT_NAMESPACE "EaseCurveEditorExtension"

namespace UE::EaseCurveTool
{

FEaseCurveEditorExtension::FEaseCurveEditorExtension(const TWeakPtr<FCurveEditor>& InWeakCurveEditor)
	: WeakCurveEditor(InWeakCurveEditor)
{
}

void FEaseCurveEditorExtension::BindCommands(TSharedRef<FUICommandList> InCommandList)
{
	
}

TSharedPtr<FExtender> FEaseCurveEditorExtension::MakeToolbarExtender(const TSharedRef<FUICommandList>& InCommandList)
{
	const TSharedRef<FExtender> Extender = MakeShared<FExtender>();

	Extender->AddToolBarExtension(TEXT("Tangents"),
		EExtensionHook::After,
		InCommandList,
		FToolBarExtensionDelegate::CreateRaw(this, &FEaseCurveEditorExtension::ExtendCurveEditorToolbar));

	return Extender;
}

void FEaseCurveEditorExtension::ExtendCurveEditorToolbar(FToolBarBuilder& ToolBarBuilder)
{
	const TAttribute<EVisibility> VisibilityAttribute = TAttribute<EVisibility>::CreateRaw(this, &FEaseCurveEditorExtension::GetToolbarButtonVisibility);

	// The section separator is added with no visibility override, so it is added manually to hide with the buttons
	ToolBarBuilder.BeginSection(TEXT("EaseCurveTool"), /*bInSectionShouldHaveSeparator=*/false);

	// Match the section separator this replaces, which is skipped when the section is first in the toolbar
	if (ToolBarBuilder.GetMultiBox()->GetBlocks().Num() > 0)
	{
		ToolBarBuilder.AddSeparator(NAME_None, VisibilityAttribute);
	}

	ToolBarBuilder.SetLabelVisibility(EVisibility::Collapsed);

	const FSlateIcon Icon = FSlateIcon(FEaseCurveStyle::Get().GetStyleSetName(), TEXT("Icon.ToolBar"));

	// The quick ease combo button below is a simple combo box, so the multibox absorbs it as this button's options
	// block and renders it as the attached ellipsis
	ToolBarBuilder.AddToolBarButton(FUIAction(
			FExecuteAction::CreateRaw(this, &FEaseCurveEditorExtension::PopupToolbarMenu),
			FCanExecuteAction::CreateRaw(this, &FEaseCurveEditorExtension::IsButtonEnabled))
		, NAME_None
		, LOCTEXT("EaseCurvePresetsLabel", "Ease Curve Presets")
		, TAttribute<FText>::CreateRaw(this, &FEaseCurveEditorExtension::GetEaseCurveTooltipText)
		, Icon
		, EUserInterfaceActionType::Button
		, NAME_None
		, VisibilityAttribute);

	ToolBarBuilder.AddComboButton(FUIAction(
			FExecuteAction(),
			FCanExecuteAction::CreateRaw(this, &FEaseCurveEditorExtension::IsButtonEnabled))
		, FOnGetContent::CreateRaw(this, &FEaseCurveEditorExtension::GetToolbarButtonMenuContent)
		, LOCTEXT("QuickEaseCurveLabel", "Quick Ease Curve")
		, TAttribute<FText>::CreateRaw(this, &FEaseCurveEditorExtension::GetEaseCurveTooltipText)
		, Icon
		, true
		, NAME_None
		, VisibilityAttribute);

	ToolBarBuilder.EndSection();
}

void FEaseCurveEditorExtension::PopupToolbarMenu()
{
	const TSharedPtr<FEaseCurveTool> ToolInstance = GetToolInstance();
	if (!ToolInstance.IsValid())
	{
		return;
	}

	const Slate::FDeprecateVector2DResult CursorPosition = FSlateApplication::Get().GetCursorPos();
	const FWidgetPath WidgetPath = FSlateApplication::Get().LocateWindowUnderMouse(CursorPosition
		, FSlateApplication::Get().GetInteractiveTopLevelWindows());
	if (!WidgetPath.IsValid())
	{
		return;
	}

	const FArrangedWidget& ArrangedButton = WidgetPath.Widgets.Last();
	const FSlateRect ButtonRect = ArrangedButton.Geometry.GetLayoutBoundingRect();

	ButtonMenu = MakeShared<FCurveEditorToolBarMenu>(ToolInstance);

	FSlateApplication::Get().PushMenu(FSlateApplication::Get().GetActiveTopLevelWindow().ToSharedRef()
		, WidgetPath
		, ButtonMenu->GenerateWidget()
		, ButtonRect.GetTopLeft()
		, FPopupTransitionEffect(FPopupTransitionEffect::ComboButton)
		, /*bFocusImmediately=*/true
		, ButtonRect.GetSize());
}

TSharedRef<SWidget> FEaseCurveEditorExtension::GetToolbarButtonMenuContent() const
{
	const TSharedPtr<FEaseCurveTool> ToolInstance = GetToolInstance();
	if (!ToolInstance.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	FMenuBuilder MenuBuilder(true, ToolInstance->GetCommandList());

	const FName ToolId = ToolInstance->GetToolId();
	const TSharedRef<SWidget> QuickPresetMenuWidget = FEaseCurveToolExtender::MakeQuickPresetMenu(ToolId);
	MenuBuilder.AddWidget(QuickPresetMenuWidget, FText::GetEmpty());

	return MenuBuilder.MakeWidget();
}

EVisibility FEaseCurveEditorExtension::GetToolbarButtonVisibility() const
{
	if (const UEaseCurveToolSettings* const ToolSettings = GetDefault<UEaseCurveToolSettings>())
	{
		return ToolSettings->ShouldShowCurveEditorToolbar() ? EVisibility::Visible : EVisibility::Collapsed;
	}
	return EVisibility::Collapsed;
}

TSharedPtr<FEaseCurveTool> FEaseCurveEditorExtension::GetToolInstance() const
{
	if (const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin())
	{
		return FEaseCurveToolExtender::FindToolInstanceByCurveEditor(CurveEditor.ToSharedRef());
	}
	return nullptr;
}

bool FEaseCurveEditorExtension::IsButtonEnabled() const
{
	if (const TSharedPtr<FEaseCurveTool> ToolInstance = GetToolInstance())
	{
		// In order to apply operations on keys other than cubic weighted, we skip checking
		// ToolInstance->GetSelectionError() == EEaseCurveToolError::None
		return ToolInstance->IsCurveEditorSelection()
			&& ToolInstance->HasCachedKeysToEase();
	}
	return false;
}

FText FEaseCurveEditorExtension::GetEaseCurveTooltipText() const
{
	static const FText DefaultTooltipText = LOCTEXT("EaseCurveTooltip", "Apply an ease curve between the selected key tangents");

	const TSharedPtr<FEaseCurveTool> ToolInstance = GetToolInstance();
	if (!ToolInstance.IsValid())
	{
		return FText::Format(LOCTEXT("NoToolInstanceTooltip", "{0}\n\nError: No tool instance!")
			, DefaultTooltipText);
	}

	if (!ToolInstance->IsCurveEditorSelection()
		|| !ToolInstance->HasCachedKeysToEase())
	{
		return FText::Format(LOCTEXT("NoSelectionTooltip", "{0}\n\nError: No selection!")
			, DefaultTooltipText);
	}

	if (ToolInstance->GetSelectionError() != EEaseCurveToolError::None)
	{
		return FText::Format(LOCTEXT("NoEaseableKeysTooltip", "{0}\n\nError: {1}")
			, DefaultTooltipText, ToolInstance->GetSelectionErrorText());
	}

	return DefaultTooltipText;
}

} // namespace UE::EaseCurveTool

#undef LOCTEXT_NAMESPACE
