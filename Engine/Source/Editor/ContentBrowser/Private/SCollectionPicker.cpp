// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCollectionPicker.h"

#include "Layout/Children.h"
#include "SCollectionView.h"

#define LOCTEXT_NAMESPACE "ContentBrowser"

void SCollectionPicker::Construct( const FArguments& InArgs )
{
	ChildSlot
	[
		SNew(SCollectionView)
		.AllowCollectionButtons(InArgs._CollectionPickerConfig.AllowCollectionButtons)
		.OnCollectionSelected(InArgs._CollectionPickerConfig.OnCollectionSelected)
		.AllowContextMenu( InArgs._CollectionPickerConfig.AllowRightClickMenu )
		.CollectionContainer(InArgs._CollectionPickerConfig.CollectionContainer)
	];
}

#undef LOCTEXT_NAMESPACE
