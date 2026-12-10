// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Input/Reply.h"
#include "SSceneOutliner.h"
#include "Templates/SharedPointer.h"

struct FSceneOutlinerInitializationOptions;

class SDataLayerOutliner : public SSceneOutliner
{
public:
	void Construct(const FArguments& InArgs, const FSceneOutlinerInitializationOptions& InitOptions)
	{
		SSceneOutliner::Construct(InArgs, InitOptions);
	}

	SDataLayerOutliner() {}
	virtual ~SDataLayerOutliner() = default;

	void CustomAddToToolbar(TSharedPtr<class SHorizontalBox> Toolbar) override;
private:
	bool CanAddSelectedActorsToSelectedDataLayers() const;
	bool CanRemoveSelectedActorsFromSelectedDataLayers() const;
	FReply OnAddSelectedActorsToSelectedDataLayersClicked();
	FReply OnRemoveSelectedActorsFromSelectedDataLayersClicked();
	TArray<class UDataLayerInstance*> GetSelectedDataLayers() const;
};
