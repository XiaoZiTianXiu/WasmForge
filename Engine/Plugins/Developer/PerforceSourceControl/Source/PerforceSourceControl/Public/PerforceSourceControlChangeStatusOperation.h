// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SourceControlOperationBase.h"

enum class EChangelistStatus
{
	Have,
	Need,
	Partial
};

struct FChangelistStatusEntry
{
	FString ChangelistNumber;
	EChangelistStatus Status;
};

/**
 * This operation wraps the p4 cstat command which returns a list of all changelists for a given
 * path and whether they are synced (have), will need to be synced (need) or partially synced.
 * As this is somewhat specific to Perforce it can only be used directly, it is not part of the shared operation
 * interfaces in SourceControlOperations.h
 */
class FPerforceSourceControlChangeStatusOperation : public FSourceControlOperationBase
{
public:
	virtual ~FPerforceSourceControlChangeStatusOperation() = default;

	virtual FName GetName() const override { return "ChangeStatus"; }

	/** Entries will be in the order they were reported in by perforce  */
	TArray<FChangelistStatusEntry> OutResults;
};
