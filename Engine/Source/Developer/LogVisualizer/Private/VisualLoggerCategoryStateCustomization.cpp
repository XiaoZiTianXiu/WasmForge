// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLoggerCategoryStateCustomization.h"

#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "PropertyHandle.h"
#include "VisualLogger/VisualLoggerSettings.h"
#include "VisualLogger/VisualLoggerUserSettings.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FVisualLoggerCategoryStateCustomization"

namespace
{
	/** Display label for an ELogVerbosity::Type value in the combobox. */
	FText VerbosityToText(const ELogVerbosity::Type Verbosity)
	{
		switch (Verbosity)
		{
			case ELogVerbosity::NoLogging:    return LOCTEXT("NoLogging",   "NoLogging");
			case ELogVerbosity::Fatal:        return LOCTEXT("Fatal",       "Fatal");
			case ELogVerbosity::Error:        return LOCTEXT("Error",       "Error");
			case ELogVerbosity::Warning:      return LOCTEXT("Warning",     "Warning");
			case ELogVerbosity::Display:      return LOCTEXT("Display",     "Display");
			case ELogVerbosity::Log:          return LOCTEXT("Log",         "Log");
			case ELogVerbosity::Verbose:      return LOCTEXT("Verbose",     "Verbose");
			case ELogVerbosity::VeryVerbose:  return LOCTEXT("VeryVerbose", "VeryVerbose");
			default:                          return LOCTEXT("Unknown",     "(unknown)");
		}
	}

	// Fixed-width cells so columns align across TMap entries even when category-name widths differ. Identical between display and recording so the two settings pages line up column-for-column.
	constexpr float LabelTextWidth = 44.f;
	constexpr float CheckboxCellWidth = 20.f;
	constexpr float VerbosityComboWidth = 130.f;
}

FVisualLoggerCategoryStateCustomization::FVisualLoggerCategoryStateCustomization(FCategoryStateLayoutConfig InConfig)
	: Config(MoveTemp(InConfig))
{
}

TSharedRef<IPropertyTypeCustomization> FVisualLoggerCategoryStateCustomization::MakeDisplayInstance()
{
	FCategoryStateLayoutConfig DisplayConfig;
	DisplayConfig.ShouldFieldName    = GET_MEMBER_NAME_CHECKED(FVisualLoggerCategoryDisplayState, bShouldRender);
	DisplayConfig.VerbosityFieldName = GET_MEMBER_NAME_CHECKED(FVisualLoggerCategoryDisplayState, RenderingMaxVerbosity);
	DisplayConfig.LabelFieldName     = GET_MEMBER_NAME_CHECKED(FVisualLoggerCategoryDisplayState, bRenderLabel);
	DisplayConfig.LeftColumnLabel    = LOCTEXT("RenderColumnLabel", "Render");
	DisplayConfig.ShouldTooltip      = LOCTEXT("ShouldRenderTooltip", "Whether VLog entries for this category should be drawn (immediate-render and trace-replay).");
	DisplayConfig.LabelTooltip       = LOCTEXT("RenderLabelTooltip", "Whether to draw the formatted label string alongside the rendered shape.");
	DisplayConfig.VerbosityTooltip   = LOCTEXT("RenderingMaxVerbosityTooltip", "Per-category verbosity cap for rendering.");
	return MakeShared<FVisualLoggerCategoryStateCustomization>(MoveTemp(DisplayConfig));
}

TSharedRef<IPropertyTypeCustomization> FVisualLoggerCategoryStateCustomization::MakeRecordingInstance()
{
	FCategoryStateLayoutConfig RecordingConfig;
	RecordingConfig.ShouldFieldName    = GET_MEMBER_NAME_CHECKED(FVisualLoggerCategoryRecordingState, bShouldRecord);
	RecordingConfig.VerbosityFieldName = GET_MEMBER_NAME_CHECKED(FVisualLoggerCategoryRecordingState, RecordingMaxVerbosity);
	RecordingConfig.LabelFieldName     = GET_MEMBER_NAME_CHECKED(FVisualLoggerCategoryRecordingState, bRecordLabel);
	RecordingConfig.LeftColumnLabel    = LOCTEXT("RecordColumnLabel", "Record");
	RecordingConfig.ShouldTooltip      = LOCTEXT("ShouldRecordTooltip", "Whether VLog entries for this category should be recorded.");
	RecordingConfig.LabelTooltip       = LOCTEXT("RecordLabelTooltip", "Whether to record the formatted label string alongside the entry.");
	RecordingConfig.VerbosityTooltip   = LOCTEXT("RecordingMaxVerbosityTooltip", "Per-category verbosity cap for recording.");
	return MakeShared<FVisualLoggerCategoryStateCustomization>(MoveTemp(RecordingConfig));
}

void FVisualLoggerCategoryStateCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils&)
{
	// Build the verbosity dropdown options once per customization instance. The combobox renders only displayable verbosities (skips NumVerbosity / mask bits).
	VerbosityOptions.Reset();
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::NoLogging));
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::Fatal));
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::Error));
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::Warning));
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::Display));
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::Log));
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::Verbose));
	VerbosityOptions.Add(MakeShared<ELogVerbosity::Type>(ELogVerbosity::VeryVerbose));

	// Pull child handles by FName. Names come from the Config (populated via GET_MEMBER_NAME_CHECKED in the factory functions).
	TSharedPtr<IPropertyHandle> ShouldHandle;
	TSharedPtr<IPropertyHandle> LabelHandle;

	uint32 ChildCount = 0;
	StructPropertyHandle->GetNumChildren(ChildCount);
	for (uint32 ChildIndex = 0; ChildIndex < ChildCount; ++ChildIndex)
	{
		const TSharedPtr<IPropertyHandle> ChildHandle = StructPropertyHandle->GetChildHandle(ChildIndex);
		if (!ChildHandle.IsValid() || ChildHandle->GetProperty() == nullptr)
		{
			continue;
		}
		const FName PropertyName = ChildHandle->GetProperty()->GetFName();
		if (PropertyName == Config.ShouldFieldName)
		{
			ShouldHandle = ChildHandle;
		}
		else if (PropertyName == Config.VerbosityFieldName)
		{
			VerbosityHandle = ChildHandle;
		}
		else if (PropertyName == Config.LabelFieldName)
		{
			LabelHandle = ChildHandle;
		}
	}

	// Single-row layout: Name | "Render"/"Record" [checkbox] | "Label" [checkbox] | Verbosity [combo].
	// CustomizeChildren is left empty (no expansion) so the struct never spreads across multiple property-panel rows.
	// Each cell groups a short STextBlock label with the control so users can tell the two checkboxes apart at a glance without relying on tooltips.
	// Fixed widths (label + checkbox per cell) keep columns aligned across TMap entries even when category-name widths differ.
	HeaderRow
	.NameContent()
	[
		StructPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(LabelTextWidth * 2 + CheckboxCellWidth * 2 + VerbosityComboWidth + 24.f)
	[
		SNew(SHorizontalBox)
		// Left-column label + Should checkbox.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 2.f, 0.f)
		[
			SNew(SBox)
			.WidthOverride(LabelTextWidth)
			[
				SNew(STextBlock)
				.Text(Config.LeftColumnLabel)
				.ToolTipText(Config.ShouldTooltip)
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.f, 0.f, 8.f, 0.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(CheckboxCellWidth)
			.ToolTipText(Config.ShouldTooltip)
			[
				ShouldHandle.IsValid() ? ShouldHandle->CreatePropertyValueWidget() : SNullWidget::NullWidget
			]
		]
		// "Label" label + label checkbox.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 2.f, 0.f)
		[
			SNew(SBox)
			.WidthOverride(LabelTextWidth)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("LabelText", "Label"))
				.ToolTipText(Config.LabelTooltip)
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.f, 0.f, 8.f, 0.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(CheckboxCellWidth)
			.ToolTipText(Config.LabelTooltip)
			[
				LabelHandle.IsValid() ? LabelHandle->CreatePropertyValueWidget() : SNullWidget::NullWidget
			]
		]
		// Verbosity combo.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(VerbosityComboWidth)
			.ToolTipText(Config.VerbosityTooltip)
			[
				SNew(SComboBox<TSharedPtr<ELogVerbosity::Type>>)
				.OptionsSource(&VerbosityOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<ELogVerbosity::Type> InOption)
				{
					return SNew(STextBlock)
						.Text(InOption.IsValid() ? VerbosityToText(*InOption) : FText::GetEmpty());
				})
				.OnSelectionChanged(this, &FVisualLoggerCategoryStateCustomization::OnVerbositySelectionChanged)
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return VerbosityToText(GetCurrentVerbosity());
					})
				]
			]
		]
	];
}

void FVisualLoggerCategoryStateCustomization::CustomizeChildren(TSharedRef<IPropertyHandle>, IDetailChildrenBuilder&, IPropertyTypeCustomizationUtils&)
{
	// Intentionally empty: all three fields are surfaced inline on the header row. Expanding children would duplicate the controls into separate rows.
}

ELogVerbosity::Type FVisualLoggerCategoryStateCustomization::GetCurrentVerbosity() const
{
	if (VerbosityHandle.IsValid())
	{
		uint8 RawValue = 0;
		// GetValue returns Success only when the property has a unique value across the selected objects. Multi-edit mismatch falls through to the (unknown) display, which is the right "indeterminate" UX.
		if (VerbosityHandle->GetValue(RawValue) == FPropertyAccess::Success)
		{
			return static_cast<ELogVerbosity::Type>(RawValue & ELogVerbosity::VerbosityMask);
		}
	}
	return ELogVerbosity::NumVerbosity;
}

void FVisualLoggerCategoryStateCustomization::SetCurrentVerbosity(const ELogVerbosity::Type Verbosity)
{
	if (VerbosityHandle.IsValid())
	{
		// IPropertyHandle::SetValue uses EPropertyValueSetFlags::DefaultFlags, which begins a transaction (undo/redo entry) and
		// fires PostEditChangeProperty with ChangeType=ValueSet.
		const uint8 RawValue = static_cast<uint8>(Verbosity) & ELogVerbosity::VerbosityMask;
		VerbosityHandle->SetValue(RawValue);
	}
}

void FVisualLoggerCategoryStateCustomization::OnVerbositySelectionChanged(TSharedPtr<ELogVerbosity::Type> NewSelection, ESelectInfo::Type)
{
	if (NewSelection.IsValid())
	{
		SetCurrentVerbosity(*NewSelection);
	}
}

#undef LOCTEXT_NAMESPACE
