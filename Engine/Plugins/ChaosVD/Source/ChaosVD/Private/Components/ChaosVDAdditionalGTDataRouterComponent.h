// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/ChaosVDSolverDataComponent.h"
#include "ChaosVDAdditionalGTDataRouterComponent.generated.h"

struct FChaosVDGameFrameDataWrapper;

/** Helper component used to re-route GT data loaded as a Solver Frame.
 * This is part of a compatibility layer to support GT data from multiple files
 * Until we refactor CVD to either support multiple GT Tracks, or remove the difference between GT track and solver track
 */
UCLASS()
class UChaosVDAdditionalGTDataRouterComponent : public UChaosVDSolverDataComponent
{
	GENERATED_BODY()

	virtual void UpdateFromSolverFrameData(const FChaosVDSolverFrameData& InSolverFrameData) override;

	virtual void ClearData() override;

	void ApplyDelayedSolverFrameDataUpdate(TSharedPtr<FChaosVDGameFrameDataWrapper> PendingFrameUpdate);
};
