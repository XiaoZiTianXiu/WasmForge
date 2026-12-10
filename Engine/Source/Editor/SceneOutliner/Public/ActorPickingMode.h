// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ActorMode.h"

#define UE_API SCENEOUTLINER_API

class FActorPickingMode : public FActorMode
{
public:
	UE_API FActorPickingMode(const FActorModeParams& Params, FOnSceneOutlinerItemPicked OnItemPickedDelegate);

	virtual ~FActorPickingMode() = default;
public:
	UE_API virtual void OnItemSelectionChanged(FSceneOutlinerTreeItemPtr Item, ESelectInfo::Type SelectionType, const FSceneOutlinerItemSelection& Selection) override;

	/** Allow the user to commit their selection by pressing enter if it is valid */
	UE_API virtual void OnFilterTextCommited(FSceneOutlinerItemSelection& Selection, ETextCommit::Type CommitType) override;

	UE_API virtual void CreateViewContent(FMenuBuilder& MenuBuilder) override;

	// Don't synchronize world selection
	virtual void SynchronizeSelection() override {};
public:
	virtual bool ShowViewButton() const override { return true; }
private:
	FOnSceneOutlinerItemPicked OnItemPicked;
};

#undef UE_API
