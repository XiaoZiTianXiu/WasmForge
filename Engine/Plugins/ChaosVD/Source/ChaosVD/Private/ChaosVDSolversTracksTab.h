// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ChaosVDTabSpawnerBase.h"

class SChaosVDSolverTracks;

/** Spawns and handles and instance for the visual debugger Solvers Tracks tab
 * Which provides playback controls for each recorded solver
 */
class FChaosVDSolversTracksTab : public FChaosVDTabSpawnerBase, public TSharedFromThis<FChaosVDSolversTracksTab>
{
public:
	FChaosVDSolversTracksTab(const FName& InTabID, TSharedPtr<FTabManager> InTabManager, TWeakPtr<SChaosVDMainTab> InOwningTabWidget) : FChaosVDTabSpawnerBase(InTabID, InTabManager, InOwningTabWidget)
	{	
	}
	
	virtual TSharedRef<SDockTab> HandleTabSpawnRequest(const FSpawnTabArgs& Args) override;

	virtual void HandleTabClosed(TSharedRef<SDockTab> InTabClosed) override;

protected:
	TSharedPtr<SChaosVDSolverTracks> SolverTracksWidget;
};
