// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include "Data/FavoriteFilterContainer.h"

class FLevelSnapshotsEditorFilters;
class UFavoriteFilterContainer;
class ULevelSnapshotsEditorData;
class SComboButton;
class SWrapBox;

class SFavoriteFilterList : public SCompoundWidget
{
public:

	~SFavoriteFilterList();
	
	SLATE_BEGIN_ARGS(SFavoriteFilterList)
	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UFavoriteFilterContainer* InModel, ULevelSnapshotsEditorData* InEditorData);

private:

	void UpdateFilterList(ULevelSnapshotsEditorData* InEditorData);

	TSharedPtr<SWrapBox> FilterList;
	TSharedPtr<SComboButton> ComboButton;

	TWeakObjectPtr<UFavoriteFilterContainer> FavoriteModel;
	FDelegateHandle ChangedFavoritesDelegateHandle;
};
