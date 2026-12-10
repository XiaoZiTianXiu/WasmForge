// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SDefaultBlendProvider.h"

#include "IPropertyRowGenerator.h"
#include "Layers/UAFLayerDefaultBlendProvider.h"
#include "PropertyHandle.h"
#include "Widgets/SLayerMemberView.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFDefaultBlendProvider"

namespace UE::UAF::Layering
{
void SDefaultBlendProvider::Construct(const FArguments& InArgs)
{
	if (!ensureMsgf(InArgs._RowGenerator.IsValid(), TEXT("Tried to create a SDefaultBlendProvider without a valid RowGenerator")))
	{
		return;
	}

	const TSharedPtr<IPropertyRowGenerator> Generator = InArgs._RowGenerator;

	RowGenerator = Generator;
	RefreshBlendModeHandle();
	Generator->OnRowsRefreshed().AddSP(this, &SDefaultBlendProvider::RefreshBlendModeHandle);

	ChildSlot
	[
		SNew(SSplitter)
		.Orientation(Orient_Horizontal)
		.PhysicalSplitterHandleSize(4.0f)
		.HitDetectionSplitterHandleSize(6.0f)
		+ SSplitter::Slot()
		.Value(0.3f)
		.SizeRule(SSplitter::ESizeRule::FractionOfParent)
		[
			SNew(SBox)
			.Padding(10.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(5.0f, 2.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("BlendModeLabel", "Blend Mode"))
					.ToolTipText(LOCTEXT("BlendModeLabelToolTip", "The blend mode this layer uses to blend its result with the pose result of the previous layer"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SLayerMemberView)
						.RowGenerator(Generator)
						.Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, BlendMode))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SBox)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(SLayerMemberView)
							.RowGenerator(Generator)
							.Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, BlendMask))
							.ToolTip(LOCTEXT("BlendMaskToolTip", "An optional blend mask to apply when blending this layers pose result with the previous layers pose"))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SBox)
					.Visibility(this, &SDefaultBlendProvider::GetBlendRotationSpaceVisibility)
					[
						SNew(SLayerMemberView)
							.RowGenerator(Generator)
							.Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, BlendRotationSpace))
							.bShowName(true)
							.NameOverride(LOCTEXT("BlendRotationSpaceLabel", "Rotation Space"))
							.ToolTip(LOCTEXT("BlendRotationSpaceToolTip", "The space to blend rotations in."))
					]
				]
			]

		]
		+ SSplitter::Slot()
		.Value(0.2f)
		.SizeRule(SSplitter::ESizeRule::FractionOfParent)
		[
			SNew(SBox)
			.Padding(10.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(5.0f, 2.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("WeightLabel", "Weight"))
					.ToolTipText(LOCTEXT("LayerWeightLabelTooltip", "The weight to use to apply this layer. 0 == this layer won't get applied at all, 1 == 100% of the layer gets applied"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SBox)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(SLayerMemberView)
							.RowGenerator(Generator)
							.Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, LayerWeight))
							.ToolTip(LOCTEXT("LayerWeightTooltip", "The weight to use to apply this layer. 0 == this layer won't get applied at all, 1 == 100% of the layer gets applied"))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(5.0f, 2.0f)
				[
					SNew(SEditableTextBox)
					.Text(FText::FromString(TEXT("Layer Debug Weight")))
					.IsEnabled(false)
				]
			]

		]
		+ SSplitter::Slot()
		.Value(0.5f)
		.SizeRule(SSplitter::ESizeRule::FractionOfParent)
		[
			SNew(SBox)
			.Padding(10.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(5.0f, 2.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("BlendSettingLabel", "Layer Blend Settings"))
					.ToolTipText(LOCTEXT("BlendSettingLabelTooltip", "These settings drive the discrete blend when a layer gets dynamically enabled or disabled during runtime"))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(0.5f)
					[
						SNew(SBox)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(SLayerMemberView)
								.RowGenerator(Generator)
								.Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, bLayerEnabled))
								.bShowName(true)
								.NameOverride(LOCTEXT("LayerEnabledLabel", "Enabled"))
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(0.5f)
					[
						SNew(SBox)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(SLayerMemberView)
								.RowGenerator(Generator)
								.Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, BlendCurve))
								.bShowName(true)
								.ToolTip(LOCTEXT("BlendCurveToolTip", "The custom blend curve to use when blending this layer in or out"))
						]
					]

				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(0.5f)
					[
						SNew(SBox)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(SLayerMemberView)
                                .RowGenerator(Generator)
                                .Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, LayerBlendInTime))
                                .bShowName(true)
                                .NameOverride(LOCTEXT("LayerBlendInTimeLabel", "Blend In Time"))
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(0.5f)
					[
						SNew(SBox)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(SLayerMemberView)
                                .RowGenerator(Generator)
                                .Member(GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, LayerBlendOutTime))
                                .bShowName(true)
                                .NameOverride(LOCTEXT("LayerBlendOutTimeLabel", "Blend Out Time"))
						]
					]

				]
			]

		]
	];
}

void SDefaultBlendProvider::RefreshBlendModeHandle()
{
	BlendModeHandle = RowGenerator.IsValid()
		? SLayerMemberView::FindMemberInNodes(RowGenerator->GetRootTreeNodes(), GET_MEMBER_NAME_CHECKED(FUAFDefaultBlendProvider, BlendMode))
		: nullptr;
}

EVisibility SDefaultBlendProvider::GetBlendRotationSpaceVisibility() const
{
	uint8 BlendMode = 0;
	if (!BlendModeHandle.IsValid() || BlendModeHandle->GetValue(BlendMode) != FPropertyAccess::Success)
	{
		// Without a single blend mode value, showing the row keeps the rotation space reachable.
		return EVisibility::Visible;
	}
	return static_cast<EUAFLayerBlendMode>(BlendMode) == EUAFLayerBlendMode::Blend ? EVisibility::Visible : EVisibility::Collapsed;
}
}

#undef LOCTEXT_NAMESPACE //UAFDefaultBlendProvider
