// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowSimulationProxy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowSimulationProxy)

void FDataflowSimulationProxy::SetSimulationGroups(const TSet<FString>& InSimulationGroups)
{
	SimulationGroups = InSimulationGroups;
}

bool FDataflowSimulationProxy::HasSimulationGroup(const FString& SimulationGroup) const
{
	return (SimulationGroups.Find(SimulationGroup) != nullptr);
}

bool FDataflowSimulationProxy::HasGroupBit(const TBitArray<>& SimulationBits) const
{
	const TBitArray<> CommonGroups = TBitArray<>::BitwiseAND(GroupBits, SimulationBits, EBitwiseOperatorFlags::MinSize);
	return (CommonGroups.CountSetBits() != 0);
}
