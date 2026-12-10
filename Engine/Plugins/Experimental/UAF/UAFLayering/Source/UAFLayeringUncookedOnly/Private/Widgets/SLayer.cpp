// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Widgets/SLayer.h"

#include "SlateOptMacros.h"
#include "UAFLayeringStyle.h"
#include "Components/VerticalBox.h"
#include "Layers/LayeringEditorUtils.h"
#include "Layers/UAFLayer.h"
#include "Widgets/SLayerMemberView.h"
#include "Widgets/SLayerName.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FUAFLayerWidget"

namespace UE::UAF::Layering
{
	
void SLayer::Construct(const FArguments& InArgs)
{
	Layer = InArgs._Layer;
	WeakOwnerLayerStackWidget = InArgs._WeakLayerStackWidget;
	ensure(Layer.IsValid());

	// One object-rooted row generator for the layer, shared by the content/blend provider widgets and the rows below.
	LayerRowGenerator = MakeLayerRowGenerator(Layer.Get());

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SBorder)
			.BorderImage(this, &SLayer::GetBackgroundBrush)
			[
				SNew(SBorder)
				.BorderImage(this, &SLayer::GetBackgroundOverlayBrush)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.MaxWidth(5.0f)
						.Padding(10.0f)
						[
							SNew(SBorder)
							.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.WhiteBackground")))
							.BorderBackgroundColor_Lambda([this]() -> FSlateColor
								{
									return GetIndicatorConfig().Color;
								})
							.ToolTipText_Lambda([this]() -> FText
								{
									return GetIndicatorConfig().ToolTip;
								})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(HAlign_Fill)
						.VAlign(VAlign_Fill)
						[
							// Grabber Button for drag and drop
							SNew(SBorder)
							.BorderImage( FAppStyle::GetBrush("NoBorder") )
							.Cursor(EMouseCursor::GrabHand)
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.Padding(8.0f)
							[
								SNew(SImage)
								.Image(FAppStyle::GetBrush("VerticalBoxDragIndicatorShort"))
								
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						[
							// Visibility button 
							SNew(SButton)
							.ContentPadding(FMargin(5.0f))
							.ButtonStyle(FAppStyle::Get(), "NoBorder")
							.ForegroundColor(FSlateColor::UseForeground())
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.ToolTipText_Lambda([this]() -> FText
								{
									if (Layer.IsValid())
									{
										switch (Layer->GetLayerState())
										{
										case EUAFLayerState::Enabled:
											return LOCTEXT("LayerVisibilityTooltip_DisablePreview", "Disable this layer for preview. It will still be enabled at runtime.");
										case EUAFLayerState::PreviewDisabled:
											return LOCTEXT("LayerVisibilityTooltip_EnablePreview", "Enable this layer for preview.");
										case EUAFLayerState::Disabled:
											return LOCTEXT("LayerVisibilityTooltip_Disabled", "This layer is currently disabled for preview and runtime.");
										default:
											return FText();
										}
									}
									return FText();
								})
							.OnClicked_Lambda([this]() -> FReply
								{
									if (Layer.IsValid())
									{
										Layer->TogglePreviewVisibility();
									}
									return FReply::Handled();
								})
							.Content()
							[
								SNew(SImage)
								.Image(this, &SLayer::GetVisibilityBrushForLayer)
							]
						]
						+ SHorizontalBox::Slot()
						.Padding(5.0f, 10.f)
						.FillContentWidth(1.0f)
						[
							SNew(SSplitter)
							.Orientation(Orient_Horizontal)
							.PhysicalSplitterHandleSize(4.0f)
							.HitDetectionSplitterHandleSize(6.0f)
							+ SSplitter::Slot()
							.Value(0.2)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(10.0f, 10.0f, 0.0f, 0.0f)
								[
									SNew(SLayerName)
									.Layer(Layer.Get())
									.WeakLayerStackWidget(WeakOwnerLayerStackWidget)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(10.0f, 5.0f)
								[
									Layer.IsValid() && Layer->IsLayerContentProviderValid()
									? Layer->GetLayerContentProvider().GetMutable().CreateLayerContentWidget(Layer.Get(), LayerRowGenerator.ToSharedRef())
									: SNullWidget::NullWidget
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(10.0f, 0.0f)
								[
									// Cached Pose Indicators
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(2.0f)
									[
										SNew(SImage)
										.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.PoseIconSmall")))
										.ColorAndOpacity(FLinearColor::Yellow)
										.Visibility_Lambda([this]() -> EVisibility
										{
											return Layer.IsValid() && Layer->RequiresCachedPoseModifier()
												? EVisibility::Visible
												: EVisibility::Collapsed;
										})
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(2.0f)
									[
										SNew(SImage)
										.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.AdditivePoseIconSmall")))
										.ColorAndOpacity(FUAFLayeringStyle::Get().GetSlateColor("Layer.Colors.AdditiveIndicator"))
										.Visibility_Lambda([this]() -> EVisibility
										{
											return Layer.IsValid() && Layer->RequiresAdditiveCachedPoseModifier()
												? EVisibility::Visible
												: EVisibility::Collapsed;
										})
									]
								]
							]
							+ SSplitter::Slot()
							.Value(0.8)
							[
								Layer.IsValid() && Layer->IsLayerBlendProviderValid()
								? Layer->GetLayerBlendProvider().GetMutable().CreateLayerBlendWidget(LayerRowGenerator.ToSharedRef())
								: SNullWidget::NullWidget
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.HAlign(HAlign_Right)
						[
							// Advanced Settings button 
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), "NoBorder")
							.ForegroundColor(FSlateColor::UseForeground())
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.ToolTipText(LOCTEXT("AdvancedLayerSettingsToolTip", "Advanced settings for this layer"))
							.OnClicked_Lambda([this]() -> FReply
								{
									ToggleAdvancedSettingExpansion();
									return FReply::Handled();
								})
							.Content()
							[
								SNew(SImage)
								.Image(this, &SLayer::GetAdvancedSettingBrushForLayer)
							]
						]

					]
					+ SVerticalBox::Slot() // Advanced Settings Container 
					.AutoHeight()
					[
						SNew(SBorder)
						.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.AdvancedSettingsBackground")))
						.Padding(10.0f)
						.Visibility_Lambda([this]() -> EVisibility
							{
								return bAdvancedSettingsExpanded
									? EVisibility::Visible
									: EVisibility::Collapsed;
							})
						[
							SNew(SSplitter)
							.Orientation(Orient_Horizontal)
							.PhysicalSplitterHandleSize(4.0f)
							.HitDetectionSplitterHandleSize(6.0f)
							+ SSplitter::Slot() // Cached Output Pose
							.Value(0.25f)
							.SizeRule(SSplitter::ESizeRule::FractionOfParent)
							[
								SNew(SVerticalBox)
								.Clipping(EWidgetClipping::ClipToBounds)
								+ SVerticalBox::Slot()
								.Padding(20.0f, 10.0f)
								.AutoHeight()
								[
									SNew(STextBlock)
									.Text(LOCTEXT("OutputPoseLabel", "Layer Output Pose"))
									.ToolTipText(LOCTEXT("OutputPoseLabelToolTip", "Set this to cache the output pose of this layer."))
								]
								+ SVerticalBox::Slot()
								.Padding(20.0f, 0.0f)
								.AutoHeight()
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.Padding(0.0f, 2.0f)
									.AutoWidth()
									[
										SNew(SImage)
										.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.PoseIconSmall")))
										.ColorAndOpacity(FLinearColor::Yellow)
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(5.0f, 0.0f)
									[
										SNew(SLayerMemberView)
										.RowGenerator(LayerRowGenerator)
										.Member(GET_MEMBER_NAME_CHECKED(UUAFLayer, LayerCachedPoseName))
									]
								]
							]
							+ SSplitter::Slot() // Cached Additive Pose
							.Value(0.55f)
							.SizeRule(SSplitter::ESizeRule::FractionOfParent)
							[
								SNew(SHorizontalBox)
								.Clipping(EWidgetClipping::ClipToBounds)
								+ SHorizontalBox::Slot() // Dynamic additive settings rows
								.AutoWidth()
								.VAlign(VAlign_Top)
								.Padding(15.0f, 5.0f)
								[
									SNew(SGridPanel)
									+ SGridPanel::Slot(0, 0)
									.VAlign(VAlign_Center)
									.Padding(0.0f, 2.0f)
									[
										SNew(STextBlock)
										.Text(LOCTEXT("AdditiveRoleLabel", "Layer Role"))
										.ToolTipText(LOCTEXT("AdditiveRoleLabelToolTip",
										"Whether this layer's own pose is used as the Source or the Base for the creation of the dynamic additive.\nIf Base: Result = Counterpart Pose - This Layer's Own pose\nIf Source: Result = This Layer's Own pose - Counterpart Pose."))
									]
									+ SGridPanel::Slot(1, 0)
									.VAlign(VAlign_Center)
									.Padding(5.0f, 2.0f)
									[
										// Source / Base role selector for this layer's cached dynamic additive
										SNew(SLayerMemberView)
										.RowGenerator(LayerRowGenerator)
										.Member(GET_MEMBER_NAME_CHECKED(UUAFLayer, LayerMakeDynamicAdditiveRole))
									]
									+ SGridPanel::Slot(0, 1)
									.VAlign(VAlign_Center)
									.Padding(0.0f, 2.0f)
									[
										// Counterpart label tracks AdditiveRole: "Base Pose" when this layer is the Source, "Source Pose" when it is the Base.
										SNew(STextBlock)
										.Text_Lambda([this]() -> FText
										{
											return Layer.IsValid()
												? LayeringEditor::FUAFLayeringEditorUtils::GetAdditiveCounterpartLabel(Layer->LayerMakeDynamicAdditiveRole)
												: FText::GetEmpty();
										})
										.ToolTipText_Lambda([this]() -> FText
										{
											return Layer.IsValid()
												? LayeringEditor::FUAFLayeringEditorUtils::GetAdditiveCounterpartToolTip(Layer->LayerMakeDynamicAdditiveRole)
												: FText::GetEmpty();
										})
									]
									+ SGridPanel::Slot(1, 1)
									.VAlign(VAlign_Center)
									.Padding(5.0f, 2.0f)
									[
										SNew(SLayerMemberView)
										.RowGenerator(LayerRowGenerator)
										.Member(GET_MEMBER_NAME_CHECKED(UUAFLayer, AdditiveCounterCachedPoseName))
									]
									+ SGridPanel::Slot(0, 2)
									.VAlign(VAlign_Center)
									.Padding(0.0f, 2.0f)
									[
										SNew(STextBlock)
										.Text(LOCTEXT("CachedAdditiveSpaceLabel", "Additive Space"))
										.ToolTipText(LOCTEXT("CachedAdditiveSpaceLabelToolTip",
										"The space the dynamic additive is created in.\nMesh Space: rotations relative to the component.\nRoot Space: rotations relative to the root bone, following any root rotation (yaw and tilt, e.g. on slopes). The root bone is never modified when applied."))
									]
									+ SGridPanel::Slot(1, 2)
									.VAlign(VAlign_Center)
									.Padding(5.0f, 2.0f)
									[
										SNew(SLayerMemberView)
										.RowGenerator(LayerRowGenerator)
										.Member(GET_MEMBER_NAME_CHECKED(UUAFLayer, DynamicAdditiveSpace))
									]
								]
								+ SHorizontalBox::Slot() // Cached additive pose output, centred against the full height of the settings rows
								.FillWidth(1.0f)
								.HAlign(HAlign_Center)
								.VAlign(VAlign_Fill)
								.Padding(20.0f, 5.0f)
								[
									SNew(SBox)
									.HAlign(HAlign_Center)
									.VAlign(VAlign_Center)
									[
										SNew(SVerticalBox)
										+ SVerticalBox::Slot()
										.AutoHeight()
										.Padding(0.0f, 0.0f, 0.0f, 5.0f)
										[
											SNew(STextBlock)
											.Text(LOCTEXT("AdditiveOutputPoseBindingLabel", "Dynamic Additive Output Pose"))
											.ToolTipText(LOCTEXT("AdditiveOutputPoseLabelToolTip", "Set this to create a dynamic additive pose of this layer and another cached pose and cache it."))
										]
										+ SVerticalBox::Slot()
										.AutoHeight()
										[
											SNew(SHorizontalBox)
											+ SHorizontalBox::Slot()
											.AutoWidth()
											.VAlign(VAlign_Center)
											.Padding(0.0f, 5.0f)
											[
												SNew(SImage)
												.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.AdditivePoseIconMedium")))
												.ColorAndOpacity(FUAFLayeringStyle::Get().GetSlateColor("Layer.Colors.AdditiveIndicator"))
											]
											+ SHorizontalBox::Slot()
											.AutoWidth()
											.VAlign(VAlign_Center)
											.Padding(5.0f, 0.0f)
											[
												// Additive binding
												SNew(SLayerMemberView)
												.RowGenerator(LayerRowGenerator)
												.Member(GET_MEMBER_NAME_CHECKED(UUAFLayer, AdditiveLayerCachedPoseName))
											]
										]
									]
								]
							]
							+ SSplitter::Slot() // LOD Threshold
							.Value(0.2f)
							.SizeRule(SSplitter::ESizeRule::FractionOfParent)
							[
								SNew(SVerticalBox)
								.Clipping(EWidgetClipping::ClipToBounds)
								+ SVerticalBox::Slot()
								.Padding(20.0f, 5.0f)
								.AutoHeight()
								[
									SNew(STextBlock)
									.Text(LOCTEXT("LODSettingLabel", "LOD Settings"))
								]
								+ SVerticalBox::Slot()
								.Padding(20.0f, 5.0f)
								.AutoHeight()
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									[
										// Icon
										SNew(SImage)
										.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.LODThreshold")))
									]
									+ SHorizontalBox::Slot()
									.Padding(5.0f, 0.0f)
									.AutoWidth()
									[
										// Binding
										SNew(SEditableTextBox)
										.Text(FText::FromString(TEXT("Mask Binding")))
										.IsEnabled(false)
									]
								]
							]
						]
					]
				]
			]
		]
	];

}

FReply SLayer::OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		ToggleAdvancedSettingExpansion();
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

const FSlateBrush* SLayer::GetVisibilityBrushForLayer() const
{
	if (Layer.IsValid())
	{
		switch (Layer->GetLayerState())
		{
		case EUAFLayerState::Enabled:
			return FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.VisibleLayerIcon"));
		case EUAFLayerState::PreviewDisabled: 
			return FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.NoPreviewLayerIcon"));
		case EUAFLayerState::Disabled:
			return FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.DisabledLayerIcon"));
		default:
			return FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.VisibleLayerIcon"));
		}
	}
	return FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.VisibleLayerIcon"));
}

const FSlateBrush* SLayer::GetAdvancedSettingBrushForLayer() const
{
	if (bAdvancedSettingsExpanded)
	{
		return FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.CloseAdvancedSettingsIcon"));
	}

	return FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.ExpandAdvancedSettingsIcon"));
}

const FSlateBrush* SLayer::GetBackgroundBrush() const
{
	return  Layer.IsValid() && Layer->GetLayerState() == EUAFLayerState::Disabled ? FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.DisabledBackground")) : FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.Background"));
}

const FSlateBrush* SLayer::GetBackgroundOverlayBrush() const
{
	// Ask providers for overrides 
	if (Layer.IsValid() && Layer->IsLayerBlendProviderValid())
	{
		if (const FSlateBrush* OverrideBrush = Layer->GetLayerBlendProvider().Get().GetOverrideLayerBackground())
		{
			return OverrideBrush;
		}
	}

	return FAppStyle::GetNoBrush();
}

void SLayer::ToggleAdvancedSettingExpansion()
{
	bAdvancedSettingsExpanded = !bAdvancedSettingsExpanded;
	if (const TSharedPtr<const SLayerStack> LayerStack = WeakOwnerLayerStackWidget.Pin())
	{
		LayerStack->RefreshListView();
	}
}

FLayerIndicatorConfig SLayer::GetIndicatorConfig() const
{
	FLayerIndicatorConfig Indicator;
	if (Layer.IsValid())
	{
		if (Layer->IsLayerContentProviderValid() && Layer->GetLayerContentProvider().Get().GetIndicatorConfigOverride(Indicator))
		{
			return Indicator;
		}

		if (Layer->IsLayerBlendProviderValid() && Layer->GetLayerBlendProvider().Get().GetIndicatorConfigOverride(Indicator))
		{
			return Indicator;
		}
	}
	
	return Indicator;
}

}

#undef LOCTEXT_NAMESPACE

