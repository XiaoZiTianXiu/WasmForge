// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRDeviceVisualizationDetails.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "XRDeviceVisualizationComponent.h"

class FProperty;

#define LOCTEXT_NAMESPACE "XRDeviceVisualizationDetails"

TSharedRef<IDetailCustomization> FXRDeviceVisualizationDetails::MakeInstance()
{
	return MakeShareable(new FXRDeviceVisualizationDetails);
}

void FXRDeviceVisualizationDetails::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	DetailLayout.GetObjectsBeingCustomized(SelectedObjects);
	IDetailCategoryBuilder& VisualizationDetails = DetailLayout.EditCategory("Visualization");

	TSharedRef<IPropertyHandle> ModelSrcProperty = DetailLayout.GetProperty(GET_MEMBER_NAME_CHECKED(UXRDeviceVisualizationComponent, DisplayModelSource));
	if (ensure(ModelSrcProperty->IsValidHandle()))
	{
		XRSourceProperty = ModelSrcProperty;
	}

	// Fixed source list — three explicit options. NAME_None is the canonical Default value so
	// existing assets (which default-construct DisplayModelSource) continue to behave as Default.
	XRSourceNames.Reset(3);
	XRSourceNames.Add(MakeShareable(new FName(NAME_None)));
	XRSourceNames.Add(MakeShareable(new FName(UXRDeviceVisualizationComponent::OpenXRDeprecatedSourceId)));
	XRSourceNames.Add(MakeShareable(new FName(UXRDeviceVisualizationComponent::CustomModelSourceId)));

	TSharedRef<IPropertyHandle> CustomMeshProperty = DetailLayout.GetProperty(GET_MEMBER_NAME_CHECKED(UXRDeviceVisualizationComponent, CustomDisplayMesh));

	TArray<TSharedRef<IPropertyHandle>> VisualizationProperties;
	VisualizationDetails.GetDefaultProperties(VisualizationProperties);

	for (TSharedRef<IPropertyHandle> VisProp : VisualizationProperties)
	{
		IDetailPropertyRow& PropertyRow = VisualizationDetails.AddProperty(VisProp);

		FProperty* RawProperty = VisProp->GetProperty();
		if (RawProperty == ModelSrcProperty->GetProperty())
		{
			CustomizeModelSourceRow(ModelSrcProperty, PropertyRow);
		}
		else if (RawProperty == CustomMeshProperty->GetProperty())
		{
			CustomizeCustomMeshRow(PropertyRow);
		}
	}
}

FText FXRDeviceVisualizationDetails::SourceDisplayText(FName Source)
{
	if (Source.IsNone() || Source == UXRDeviceVisualizationComponent::DefaultModelSourceId)
	{
		return LOCTEXT("DefaultModelSrc", "OpenXR Runtime");
	}
	if (Source == UXRDeviceVisualizationComponent::OpenXRDeprecatedSourceId)
	{
		return LOCTEXT("OpenXRDeprecatedModelSrc", "Engine Assets (Deprecated)");
	}
	if (Source == UXRDeviceVisualizationComponent::CustomModelSourceId)
	{
		return LOCTEXT("CustomModelSrc", "Custom Mesh");
	}
	// Forward-compat: anything else (custom plugin name) shows its raw FName.
	return FText::FromName(Source);
}

FText FXRDeviceVisualizationDetails::SourceTooltipText(FName Source)
{
	if (Source.IsNone() || Source == UXRDeviceVisualizationComponent::DefaultModelSourceId)
	{
		return LOCTEXT("DefaultModelSrcTooltip",
			"Use the runtime render model from XR_EXT_render_model. The OpenXR runtime supplies the controller's actual mesh, so visuals match the physical device without shipping per-controller assets. Recommended for new content.");
	}
	if (Source == UXRDeviceVisualizationComponent::OpenXRDeprecatedSourceId)
	{
		return LOCTEXT("OpenXRDeprecatedModelSrcTooltip",
			"Use the engine's built-in controller mesh table. Limited to devices that ship with the engine and ignores any runtime-provided model. Scheduled for removal — prefer OpenXR Runtime for new work.");
	}
	if (Source == UXRDeviceVisualizationComponent::CustomModelSourceId)
	{
		return LOCTEXT("CustomModelSrcTooltip",
			"Render the static mesh specified in the Custom Display Mesh property below.");
	}
	return FText::GetEmpty();
}

void FXRDeviceVisualizationDetails::SetSourcePropertyValue(const FName NewSystemName)
{
	if (XRSourceProperty.IsValid())
	{
		XRSourceProperty->SetValue(NewSystemName);
	}
}

void FXRDeviceVisualizationDetails::UpdateSourceSelection(TSharedPtr<FName> NewSelection)
{
	if (NewSelection.IsValid())
	{
		SetSourcePropertyValue(*NewSelection);
	}
}

void FXRDeviceVisualizationDetails::CustomizeModelSourceRow(TSharedRef<IPropertyHandle>& Property, IDetailPropertyRow& PropertyRow)
{
	const FText ToolTip = Property->GetToolTipText();

	FResetToDefaultOverride ResetOverride = FResetToDefaultOverride::Create(
		FIsResetToDefaultVisible::CreateSP(this, &FXRDeviceVisualizationDetails::IsSourceValueModified),
		FResetToDefaultHandler::CreateSP(this, &FXRDeviceVisualizationDetails::OnResetSourceValue)
	);
	PropertyRow.OverrideResetToDefault(ResetOverride);

	PropertyRow.CustomWidget()
		.NameContent()
		[
			Property->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(SComboButton)
				.ContentPadding(FMargin(0,0,5,0))
				.ButtonContent()
				[
					SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("NoBorder"))
						.Padding(FMargin(0, 0, 5, 0))
					[
						SNew(STextBlock)
							.Text(this, &FXRDeviceVisualizationDetails::OnGetSelectedSourceText)
							.ToolTipText(ToolTip)
							.Font(IDetailLayoutBuilder::GetDetailFont())
					]
				]
				.MenuContent()
				[
					SNew(SVerticalBox)
						+SVerticalBox::Slot()
							.AutoHeight()
							.MaxHeight(400.0f)
						[
							SNew(SListView< TSharedPtr<FName> >)
								.ListItemsSource(&XRSourceNames)
								.OnGenerateRow(this, &FXRDeviceVisualizationDetails::MakeSourceSelectionWidget)
								.OnSelectionChanged(this, &FXRDeviceVisualizationDetails::OnSourceSelectionChanged)
						]
				]
		];
}

void FXRDeviceVisualizationDetails::OnResetSourceValue(TSharedPtr<IPropertyHandle> /*PropertyHandle*/)
{
	SetSourcePropertyValue(NAME_None);
}

bool FXRDeviceVisualizationDetails::IsSourceValueModified(TSharedPtr<IPropertyHandle> PropertyHandle)
{
	FName CurrentValue;
	PropertyHandle->GetValue(CurrentValue);
	return !CurrentValue.IsNone();
}

FText FXRDeviceVisualizationDetails::OnGetSelectedSourceText() const
{
	FName PropertyValue;
	if (XRSourceProperty.IsValid())
	{
		XRSourceProperty->GetValue(PropertyValue);
	}
	return SourceDisplayText(PropertyValue);
}

TSharedRef<ITableRow> FXRDeviceVisualizationDetails::MakeSourceSelectionWidget(TSharedPtr<FName> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const FName ItemName = Item.IsValid() ? *Item : NAME_None;
	return SNew(STableRow<TSharedPtr<FName>>, OwnerTable)
		.ToolTipText(SourceTooltipText(ItemName))
		[
			SNew(STextBlock)
				.Text(SourceDisplayText(ItemName))
		];
}

void FXRDeviceVisualizationDetails::OnSourceSelectionChanged(TSharedPtr<FName> NewSelection, ESelectInfo::Type /*SelectInfo*/)
{
	UpdateSourceSelection(NewSelection);
}

void FXRDeviceVisualizationDetails::CustomizeCustomMeshRow(IDetailPropertyRow& PropertyRow)
{
	if (!UseCustomMeshAttr.IsBound())
	{
		UseCustomMeshAttr.Bind(this, &FXRDeviceVisualizationDetails::IsCustomMeshPropertyEnabled);
	}
	PropertyRow.EditCondition(UseCustomMeshAttr, nullptr);
}

bool FXRDeviceVisualizationDetails::IsCustomMeshPropertyEnabled() const
{
	FName SourceSetting;
	if (XRSourceProperty.IsValid())
	{
		XRSourceProperty->GetValue(SourceSetting);
	}
	return SourceSetting == UXRDeviceVisualizationComponent::CustomModelSourceId;
}

#undef LOCTEXT_NAMESPACE
