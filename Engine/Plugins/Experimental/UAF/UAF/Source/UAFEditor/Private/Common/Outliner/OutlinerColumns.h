// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneOutlinerColumn.h"

namespace UE::UAF::Editor
{
class FOutlinerAccessSpecifierColumn : public ISceneOutlinerColumn
{
public:
	static FName GetID();

	FOutlinerAccessSpecifierColumn(ISceneOutliner& SceneOutliner);

	// ISceneOutlinerColumn interface
	virtual FName GetColumnID() override final { return GetID(); }
	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override final;
	virtual const TSharedRef<SWidget> ConstructRowWidget(FSceneOutlinerTreeItemRef TreeItem, const STableRow<FSceneOutlinerTreeItemPtr>& Row) override final;
	virtual bool SupportsSorting() const override final { return false; }

private:
	TWeakPtr<ISceneOutliner> WeakSceneOutliner;
};
}
