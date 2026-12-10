// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LoreSourceControlSchema.h"
#include "ISourceControlChangelist.h"

class FLoreSourceControlChangelist : public ISourceControlChangelist
{
public:
	FLoreSourceControlChangelist();

	explicit FLoreSourceControlChangelist(const LoreSchema::FSnapshot& InSnapshot)
		: Snapshot(InSnapshot)
	{
	}

	virtual bool CanDelete() const override
	{
		return !IsDefault();
	}

	bool operator==(const FLoreSourceControlChangelist& InOther) const
	{
		return Snapshot.Id == InOther.Snapshot.Id;
	}

	bool operator!=(const FLoreSourceControlChangelist& InOther) const
	{
		return Snapshot.Id != InOther.Snapshot.Id;
	}

	virtual bool IsDefault() const override
	{
		return false;
	}

	friend FORCEINLINE uint32 GetTypeHash(const FLoreSourceControlChangelist& LoreSnapshot)
	{
		return GetTypeHash(LoreSnapshot.Snapshot.Id);
	}

	FString ToString() const
	{
		return Snapshot.Id;
	}

	uint64 ToInt() const
	{
		return Snapshot.Sequence;
	}

	virtual FString GetIdentifier() const override
	{
		return ToString();
	}

	const LoreSchema::FSnapshot& GetSnapshot()
	{
		return Snapshot;
	}

private:
	LoreSchema::FSnapshot Snapshot;
};

typedef TSharedRef<class FLoreSourceControlChangelist, ESPMode::ThreadSafe> FLoreSourceControlChangelistRef;