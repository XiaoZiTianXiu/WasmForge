// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SSKMQuickAccessMenu.h"

#include "Framework/MultiBox/MultiBoxBuilder.h"

void SSkeletalMeshModelingToolsQuickAccessMenu::Construct(const FArguments& InArgs)
{
	FMenuBuilder MenuBuilder(/*bShouldCloseWindowAfterMenuSelection=*/true, InArgs._CommandList);
	InArgs._OnPopulateMenu.ExecuteIfBound(MenuBuilder);

	ChildSlot
	[
		MenuBuilder.MakeWidget()
	];
}
