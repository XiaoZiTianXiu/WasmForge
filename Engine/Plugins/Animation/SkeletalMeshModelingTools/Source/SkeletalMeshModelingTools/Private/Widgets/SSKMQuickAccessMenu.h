// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class FMenuBuilder;
class FUICommandList;

DECLARE_DELEGATE_OneParam(FOnPopulateSKMQuickAccessMenu, FMenuBuilder& /*MenuBuilder*/);

/**
 * Thin Slate host for the Skeletal Mesh Modeling Tools quick-access menu.
 */
class SSkeletalMeshModelingToolsQuickAccessMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSkeletalMeshModelingToolsQuickAccessMenu) {}
		// Should be the toolkit's command list so existing MapAction handlers fire when entries are clicked.
		SLATE_ARGUMENT(TSharedPtr<FUICommandList>, CommandList)
		SLATE_EVENT(FOnPopulateSKMQuickAccessMenu, OnPopulateMenu)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
