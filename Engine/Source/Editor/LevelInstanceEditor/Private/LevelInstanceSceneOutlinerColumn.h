// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneOutlinerFwd.h"
#include "ISceneOutliner.h"
#include "ISceneOutlinerColumn.h"
#include "Widgets/Views/SHeaderRow.h"

template<typename ItemType> class STableRow;
class FLevelInstanceSceneOutlinerColumn : public ISceneOutlinerColumn
{
public:
	FLevelInstanceSceneOutlinerColumn(ISceneOutliner& SceneOutliner)
		: WeakOutliner(StaticCastSharedRef<ISceneOutliner>(SceneOutliner.AsShared())) {}
	virtual ~FLevelInstanceSceneOutlinerColumn() = default;
	static FName GetID();

	//~ Begin ISceneOutlinerColumn Interface
	virtual FName GetColumnID() override { return GetID(); }
	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override;
	virtual const TSharedRef<SWidget> ConstructRowWidget(FSceneOutlinerTreeItemRef TreeItem, const STableRow<FSceneOutlinerTreeItemPtr>& Row) override;
	virtual bool SupportsSorting() const override { return false; }
	//~ End ISceneOutlinerColumn Interface

private:
	TWeakPtr<ISceneOutliner> WeakOutliner;
};
