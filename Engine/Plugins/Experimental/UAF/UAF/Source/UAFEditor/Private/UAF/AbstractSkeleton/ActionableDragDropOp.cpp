// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/ActionableDragDropOp.h"

namespace UE::UAF::Editor
{
	TSharedRef<SWidget> FActionableDragDropOp::GetActionDecorator(const TAttribute<FDropActionDescription>& InActionDescription) const
	{
		return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(FMargin(2.0f))
		[
			SNew(SImage)
			.Image_Lambda([this]()
			{
				return DropActionDescription.IsSet() ? DropActionDescription.Get().Icon : nullptr;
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
				return DropActionDescription.IsSet() ? DropActionDescription.Get().Description : FText::GetEmpty();
			})
		];
	}
}