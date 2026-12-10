// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AbstractSkeleton/ActionableDragDropOp.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UAFStyle.h"

namespace UE::UAF::Editor
{
	class FLabelDragDropOp : public FActionableDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FLabelDragDropOp, FActionableDragDropOp)

		static TSharedRef<FLabelDragDropOp> New(FUAFLabelReference InLabel)
		{
			TSharedRef<FLabelDragDropOp> Operation = MakeShared<FLabelDragDropOp>();
			Operation->Label = InLabel;

			Operation->Construct();

			return Operation;
		}

		virtual TSharedRef<SWidget> GetNonActionDecorator() const override
		{
			return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(FMargin(2.0f))
			[
				SNew(SImage)
				.Image(FUAFStyle::Get().GetBrush("AbstractSkeleton.Label"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(FMargin(2.0f))
			[
				SNew(STextBlock)
				.Text(FText::FromName(Label.FindName()))
			];
		}

		FUAFLabelReference Label;
	};
}