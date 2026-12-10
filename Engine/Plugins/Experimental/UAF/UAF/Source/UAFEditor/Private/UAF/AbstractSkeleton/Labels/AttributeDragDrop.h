// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Widgets/Layout/SWidgetSwitcher.h"

class UAbstractSkeletonLabelBinding;

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::FAttributeDragDropOp"

namespace UE::UAF::Editor
{
	class FAttributeDragDropOp : public FDecoratedDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FAttributeDragDropOp, FDecoratedDragDropOp)

		static TSharedRef<FAttributeDragDropOp> New(const TWeakObjectPtr<UAbstractSkeletonLabelBinding> InLabelBinding, const FName InAttributeName, const UScriptStruct* InAttributeType)
		{
			TSharedRef<FAttributeDragDropOp> Operation = MakeShared<FAttributeDragDropOp>();
			Operation->LabelBinding = InLabelBinding;
			Operation->AttributeName = InAttributeName;
			Operation->AttributeType = InAttributeType;
			
			Operation->Construct();

			return Operation;
		}

		TSharedPtr<SWidget> GetDefaultDecorator() const override
		{
			return SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			.Padding(FMargin(8.0f, 4.0f))
			[
				SNew(SWidgetSwitcher)
				.WidgetIndex_Lambda([this]()
				{
					return DropActionDescription.IsSet() ? 1 : 0;
				})
				+ SWidgetSwitcher::Slot()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(2.0f))
					[
						SNew(SImage)
						.Image(FAppStyle::Get().GetBrush(AttributeType == FBoneTransformAnimationAttribute::StaticStruct() ? "SkeletonTree.Bone" : "AnimGraph.Attribute.Attributes.Icon"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(2.0f))
					[
						SNew(STextBlock)
						.Text(FText::FromName(AttributeName))
					]
				]
				+ SWidgetSwitcher::Slot()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(2.0f))
					[
						SNew(SImage)
						.Image_Lambda([this]()
						{
							return DropActionDescription->Icon;
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(FMargin(2.0f))
					[
						SNew(SRichTextBlock)
						.DecoratorStyleSet(&FAppStyle::Get())
						.Text_Lambda([this]()
						{
							return DropActionDescription.IsSet() ? DropActionDescription->Description : FText::GetEmpty();
						})
					]
				]
			];
		}

		struct FDropActionDescription
		{
			const FSlateBrush* Icon = nullptr;
			FText Description;
		};

		void SetDropActionDescription(FDropActionDescription InDropActionDescription)
		{
			DropActionDescription = InDropActionDescription;
		}

		void ClearDropActionDescription()
		{
			DropActionDescription.Reset();
		}

		TWeakObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
		FName AttributeName;
		const UScriptStruct* AttributeType = nullptr;
		TOptional<FDropActionDescription> DropActionDescription;
	};
}

#undef LOCTEXT_NAMESPACE