// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneOutliner.h"
#include "ISceneOutlinerColumn.h"

namespace UE::UAF::Editor
{

class FFunctionsOutlinerOutputColumn : public ISceneOutlinerColumn
{
public:
	static FName GetID();

	FFunctionsOutlinerOutputColumn(ISceneOutliner& SceneOutliner);

	// ISceneOutlinerColumn interface
	virtual FName GetColumnID() override { return GetID(); }
	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override;
	virtual const TSharedRef<SWidget> ConstructRowWidget(FSceneOutlinerTreeItemRef TreeItem, const STableRow<FSceneOutlinerTreeItemPtr>& Row) override;
	virtual bool SupportsSorting() const override { return false; }

private:
	TWeakPtr<ISceneOutliner> WeakSceneOutliner;
};

// Hidden-by-default column displaying the function's stable variant GUID. Useful for
// debugging rename/identity issues. Toggle visibility via the outliner header's column menu.
class FFunctionsOutlinerGuidColumn : public ISceneOutlinerColumn
{
public:
	static FName GetID();

	FFunctionsOutlinerGuidColumn(ISceneOutliner& SceneOutliner)
		: WeakSceneOutliner(StaticCastSharedRef<ISceneOutliner>(SceneOutliner.AsShared()))
		{}

	// ISceneOutlinerColumn interface
	virtual FName GetColumnID() override { return GetID(); }
	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override;
	virtual const TSharedRef<SWidget> ConstructRowWidget(FSceneOutlinerTreeItemRef TreeItem, const STableRow<FSceneOutlinerTreeItemPtr>& Row) override;
	virtual bool SupportsSorting() const override { return false; }

private:
	TWeakPtr<ISceneOutliner> WeakSceneOutliner;
};

}
