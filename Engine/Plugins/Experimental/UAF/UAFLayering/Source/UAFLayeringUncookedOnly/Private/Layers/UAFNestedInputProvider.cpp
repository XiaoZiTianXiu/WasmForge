// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/UAFNestedInputProvider.h"

#include "AnimNodes/UAFNestedLayerInputNode.h"
#include "UAFLayeringStyle.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "UAFNestedInputProvider"

URigVMPin* FUAFNestedInputProvider::CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)
{
	LayerCreationContext.CompileSettings.ReportError(
		TEXT("Nested Input content providers are not supported in a trait based context. Consider changing the generation mode on the layer stack to AnimNodeOnly."));
	return nullptr;
}

bool FUAFNestedInputProvider::CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData)
{
	OutAnimNodeData = UE::UAF::FUAFAnimNodeDescEx::Make(TInstancedStruct<UE::UAF::Layering::FUAFNestedLayerInputNodeDesc>::Make(), {});
	return true;
}

TSharedRef<SWidget> FUAFNestedInputProvider::CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.0f, 4.0f)
		[
			SNew(SBorder)
			.BorderImage(FUAFLayeringStyle::Get().GetBrush("Layer.ContentBoxBackground"))
			.Padding(FMargin(10.0f, 15.0f))
			.ToolTipText(LOCTEXT("OuterPoseInputTooltip", "Whatever pose is provided by the outer structure to this layer stack will be used as the base pose for this layer stack"))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.WidthOverride(32.0f)
					.HeightOverride(32.0f)
					[
						SNew(SImage)
						.Image(FUAFLayeringStyle::Get().GetBrush("Layer.NestedLayerPoseIconSmall"))
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("OuterPoseInputLabel", "Outer Pose Input"))
				]
			]
		];
}

#undef LOCTEXT_NAMESPACE //UAFNestedInputProvider
