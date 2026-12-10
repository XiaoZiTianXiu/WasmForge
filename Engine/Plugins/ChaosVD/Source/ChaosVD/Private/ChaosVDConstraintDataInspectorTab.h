// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosVDTabSpawnerBase.h"
#include "Templates/SharedPointer.h"

class SChaosVDConstraintDataInspector;
class SChaosVDSceneQueryDataInspector;

/** Spawns and handles and instance for the visual debugger Constraints Inspector tab */
class FChaosVDConstraintDataInspectorTab final : public FChaosVDTabSpawnerBase
{
public:
	FChaosVDConstraintDataInspectorTab(const FName& InTabID, const TSharedPtr<FTabManager>& InTabManager, const TWeakPtr<SChaosVDMainTab>& InOwningTabWidget)
		: FChaosVDTabSpawnerBase(InTabID, InTabManager, InOwningTabWidget)
	{
	}

	virtual ~FChaosVDConstraintDataInspectorTab() override;
	virtual TSharedRef<SDockTab> HandleTabSpawnRequest(const FSpawnTabArgs& Args) override;
	virtual void HandleTabClosed(TSharedRef<SDockTab> InTabClosed) override;

	TWeakPtr<SChaosVDConstraintDataInspector> GetConstraintDataInspectorInstance() const { return ConstraintDataInspector; }

protected:
	TSharedPtr<SChaosVDConstraintDataInspector> ConstraintDataInspector;
};
