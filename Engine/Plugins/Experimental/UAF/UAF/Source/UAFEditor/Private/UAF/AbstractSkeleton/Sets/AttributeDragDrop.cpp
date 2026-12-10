// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Sets/AttributeDragDrop.h"

#include "Widgets/Text/SRichTextBlock.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::FSetBindingEditor_AttributesDragDropOp"

namespace UE::UAF::Editor
{
	TSharedRef<FSetBindingEditor_AttributesDragDropOp> FSetBindingEditor_AttributesDragDropOp::New(TArray<FName>&& InAttributes)
	{
		TSharedRef<FSetBindingEditor_AttributesDragDropOp> Operation = MakeShared<FSetBindingEditor_AttributesDragDropOp>();
		Operation->Attributes = MoveTemp(InAttributes);

		Operation->Construct();

		return Operation;
	}

	TSharedPtr<SWidget> FSetBindingEditor_AttributesDragDropOp::GetDefaultDecorator() const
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
					.Image(FAppStyle::Get().GetBrush("AnimGraph.Attribute.Attributes.Icon"))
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
					.Text(Attributes.Num() == 1
							? FText::FromName(Attributes[0])
							: FText::Format(LOCTEXT("MultipleAttributesTooltip", "{0} attributes"), FText::AsNumber(Attributes.Num())))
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
							return Attributes.Num() > 1
								? FText::Format(LOCTEXT("BindAttributesToSetTooltip_MultipleBones", "Bind <RichTextBlock.Bold>{0} attributes</> to <RichTextBlock.Bold>{1}</>"), FText::AsNumber(Attributes.Num()), FText::FromName(HoveredLabel))
								: FText::Format(LOCTEXT("BindAttributesToSetTooltip_SingleBone", "Bind <RichTextBlock.Bold>{0}</> to <RichTextBlock.Bold>{1}</>"), FText::FromName(Attributes[0]), FText::FromName(HoveredLabel));
						})
				]
			];
		}
}

#undef LOCTEXT_NAMESPACE