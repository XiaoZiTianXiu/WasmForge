// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ISourceControlState.h"

class FPlasticSourceControlLock
{
public:
	int32 ItemId = ISourceControlState::INVALID_REVISION;
	FString Path;
	FString Status;
	bool bIsLocked = false;
	FDateTime Date;
	FString Owner;
	FString DestinationBranch;
	FString Branch;
	FString Workspace;

	void PopulateSearchString(TArray<FString>& OutStrings) const
	{
		OutStrings.Emplace(Path);
		OutStrings.Emplace(Owner);
		OutStrings.Emplace(Branch);
		OutStrings.Emplace(Workspace);
	}
};

typedef TSharedRef<class FPlasticSourceControlLock, ESPMode::ThreadSafe> FPlasticSourceControlLockRef;
typedef TSharedPtr<class FPlasticSourceControlLock, ESPMode::ThreadSafe> FPlasticSourceControlLockPtr;
