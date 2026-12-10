// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// #include "SceneOutlinerPublicTypes.h"
#include "ISceneOutlinerColumn.h"
#include "SceneOutlinerFwd.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Widgets/Views/SHeaderRow.h"

class ISceneOutliner;
class SWidget;
struct FSlateBrush;
template <typename ItemType> class STableRow;

namespace Sequencer
{

/**
 * A custom column for the SceneOutliner to display if the Actor row is Spawnable 
 */
class FSequencerSpawnableColumn : public ISceneOutlinerColumn
{

public:
	FSequencerSpawnableColumn() {}
	FSequencerSpawnableColumn(ISceneOutliner& InSceneOutliner) {}

	static FName GetID();

	virtual FName GetColumnID() override;

	virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override;
	
	virtual const TSharedRef< SWidget > ConstructRowWidget( FSceneOutlinerTreeItemRef TreeItem, const STableRow<FSceneOutlinerTreeItemPtr>& Row ) override;

	const FSlateBrush* GetSpawnableIcon( FSceneOutlinerTreeItemRef TreeItem ) const;
	
};

}