// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Trace/DataProcessors/ChaosVDDataProcessorBase.h"

struct FChaosVDSolverFrameData;
struct FChaosVDFrameStageData;
struct FChaosVDConstraint;

/**
 * Data processor implementation that is able to deserialize traced Constraints
 */
class FChaosVDConstraintDataProcessor final : public FChaosVDDataProcessorBase
{
public:
	explicit FChaosVDConstraintDataProcessor();
	
	virtual bool ProcessRawData(const TArray<uint8>& InData) override;

	void AddConstraintToParticleIDMap(const FChaosVDConstraint& InConstraintData, int32 ParticleID, FChaosVDFrameStageData& InSolverStageData);
};
