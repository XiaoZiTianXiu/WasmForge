// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAvaBroadcastOutputTreeItem.h"

#include "Broadcast/OutputDevices/AvaBroadcastOutputTreeItem.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SAvaBroadcastOutputTreeItem::Construct(const FArguments& InArgs, const TSharedPtr<FAvaBroadcastOutputTreeItem>& InOutputTreeItem)
{
	check(InOutputTreeItem.IsValid());
	OutputTreeItemWeak = InOutputTreeItem;

	ChildSlot
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SImage)
				.Image(InOutputTreeItem->GetIconBrush())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.Padding(5.f, 0.f, 0.f, 0.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(InOutputTreeItem->GetDisplayName())
			]
		];
}
