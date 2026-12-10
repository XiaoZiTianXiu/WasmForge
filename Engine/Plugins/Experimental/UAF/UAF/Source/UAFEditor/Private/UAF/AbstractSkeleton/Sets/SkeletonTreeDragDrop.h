// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SSetSkeletonTree.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Widgets/Text/SRichTextBlock.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::FSetBindingEditor_BonesDragDropOp"

namespace UE::UAF::Editor
{
	class FSetBindingEditor_BonesDragDropOp : public FDecoratedDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FSetBindingEditor_BonesDragDropOp, FDecoratedDragDropOp)

		struct FBonePayload
		{
			FName BoneName;
		};

		static TSharedRef<FSetBindingEditor_BonesDragDropOp> New(TArray<FBonePayload>&& InItems)
		{
			TSharedRef<FSetBindingEditor_BonesDragDropOp> Operation = MakeShared<FSetBindingEditor_BonesDragDropOp>();
			Operation->Bones = MoveTemp(InItems);

			check(!Operation->Bones.IsEmpty());
			
			Operation->Construct();

			return Operation;
		}

		TSharedPtr<SWidget> GetDefaultDecorator() const override
		{
			return SNew(SBorder)
			.Visibility(EVisibility::Visible)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			.Padding(FMargin(8.0f, 4.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(2.0f))
				[
					SNew(SImage)
					.Visibility_Lambda([this]()
						{
							return HoveredLabel != NAME_None ? EVisibility::Collapsed : EVisibility::Visible;
						})
					.Image(FAppStyle::Get().GetBrush("SkeletonTree.Bone"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(2.0f))
				[
					SNew(STextBlock)
					.Visibility_Lambda([this]()
						{
							return HoveredLabel != NAME_None ? EVisibility::Collapsed : EVisibility::Visible;
						})
					.Text(Bones.Num() == 1
							? FText::FromName(Bones[0].BoneName)
							: FText::Format(LOCTEXT("MultipleBonesTooltip", "{0} bones"), FText::AsNumber(Bones.Num())))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(2.0f))
				[
					SNew(SImage)
					.Visibility_Lambda([this]()
						{
							return HoveredLabel == NAME_None ? EVisibility::Collapsed : EVisibility::Visible;
						})
					.Image(FAppStyle::Get().GetBrush("Icons.Link"))
					.ColorAndOpacity(FAppStyle::Get().GetSlateColor("Colors.AccentBlue"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(2.0f))
				[
					SNew(SRichTextBlock)
					.DecoratorStyleSet(&FAppStyle::Get())
					.Visibility_Lambda([this]()
						{
							return HoveredLabel == NAME_None ? EVisibility::Collapsed : EVisibility::Visible;
						})
					.Text_Lambda([this]()
						{
							return Bones.Num() > 1
								? FText::Format(LOCTEXT("BindBonesToSetTooltip_MultipleBones", "Bind <RichTextBlock.Bold>{0} bones</> to <RichTextBlock.Bold>{1}</>"), FText::AsNumber(Bones.Num()), FText::FromName(HoveredLabel))
								: FText::Format(LOCTEXT("BindBonesToSetTooltip_SingleBone", "Bind <RichTextBlock.Bold>{0}</> to <RichTextBlock.Bold>{1}</>"), FText::FromName(Bones[0].BoneName), FText::FromName(HoveredLabel));
						})
				]
			];
		}

		void SetHoveredLabel(const FName InLabel)
		{
			HoveredLabel = InLabel;
		}
		
		TArray<FBonePayload> Bones;
		
	private:
		FName HoveredLabel;
	};
}

#undef LOCTEXT_NAMESPACE