// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/UAFBaseLayer.h"

#include "UAFLayeringStyle.h"
#include "Components/HorizontalBox.h"
#include "Layers/UAFLayerAssetProvider.h"
#include "Widgets/SLayerMemberView.h"
#include "Widgets/SLayerName.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FUAFLayeringEditorModule"

UUAFBaseLayer::UUAFBaseLayer()
{
	SetLayerContentProvider(TInstancedStruct<FUAFLayerAssetProvider>::Make());
	LayerBlendProvider.Reset();
}

TSharedRef<SWidget> UUAFBaseLayer::CreateLayerWidget(TWeakPtr<const UE::UAF::Layering::SLayerStack> WeakLayerStackWidget)
{
	// One object-rooted row generator for this layer, shared by the content widget and the cached-pose row below.
	const TSharedRef<IPropertyRowGenerator> LayerRowGenerator = UE::UAF::Layering::MakeLayerRowGenerator(this);

	return SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SBorder)
				.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.BaseLayerBackground")))
				.Padding(FMargin(0.0f, 20.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(5.0f, 10.f)
						[
							SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(10.0f, 0.0f)
								[
									SNew(UE::UAF::Layering::SLayerName)
									.Layer(this)
									.WeakLayerStackWidget(WeakLayerStackWidget)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(10.0f, 5.0f)
								[
									LayerContentProvider.IsValid() ? LayerContentProvider.GetMutable().CreateLayerContentWidget(this, LayerRowGenerator) : SNullWidget::NullWidget
								]
						]
					+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SVerticalBox)
							+SVerticalBox::Slot()
							.Padding(20.0f, 30.0f, 10.0f, 5.0f)
							.AutoHeight()
								[
									// Base Layer Cached Pose
									SNew(STextBlock)
										.Text(LOCTEXT("BaseLayerOutputPoseLabel", "Base Layer Output Pose"))
										.ToolTipText(LOCTEXT("BaseLayerOutputPoseTooltip", "Set this to cache the pose of the base layer."))
								]
							+SVerticalBox::Slot()
							.Padding(20.0f, 2.0f)
							.AutoHeight()
								[
									SNew(SHorizontalBox)
									.Clipping(EWidgetClipping::ClipToBounds)
									+SHorizontalBox::Slot()
									.Padding(0.0f, 2.0f)
									.AutoWidth()
									[
										SNew(SImage)
										.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.PoseIconSmall")))
									]
									+SHorizontalBox::Slot()
									.Padding(5.0f, 0.0f)
									[
										SNew(UE::UAF::Layering::SLayerMemberView)
										.RowGenerator(LayerRowGenerator)
										.Member(GET_MEMBER_NAME_CHECKED(UUAFBaseLayer, LayerCachedPoseName))
									]
								]
						]
				]
		];
}

#undef LOCTEXT_NAMESPACE
