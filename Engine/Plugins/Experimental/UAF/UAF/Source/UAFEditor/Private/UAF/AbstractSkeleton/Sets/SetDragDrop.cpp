// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/Sets/SetDragDrop.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::FSetDragDropOp"

namespace UE::UAF::Editor
{
	TSharedRef<FSetDragDropOp> FSetDragDropOp::New(TArray<FUAFSetReference>&& InSets)
	{
		check(InSets.Num() >= 1);
	
		TSharedRef<FSetDragDropOp> Operation = MakeShared<FSetDragDropOp>();

		Operation->SetsText = InSets.Num() == 1
			? FText::FromName(InSets[0].FindName())
			: FText::Format(LOCTEXT("NumSets", "{0} sets"), FText::AsNumber(InSets.Num()));
			
		Operation->Sets = MoveTemp(InSets);
		Operation->Construct();

		return Operation;
	}

	TSharedRef<SWidget> FSetDragDropOp::GetNonActionDecorator() const
	{
		return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(FMargin(2.0f))
		[
			SNew(SImage)
			.Image(FUAFStyle::Get().GetBrush("AbstractSkeleton.Set"))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(FMargin(2.0f))
		[
			SNew(STextBlock)
			.Text(SetsText)
		];
	}
}

#undef LOCTEXT_NAMESPACE