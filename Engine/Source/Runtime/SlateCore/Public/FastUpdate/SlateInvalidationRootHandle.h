// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FSlateInvalidationRoot;

struct FSlateInvalidationRootHandle
{
public:
	FSlateInvalidationRootHandle();
	FSlateInvalidationRootHandle(int32 UniqueId);

	int32 GetUniqueId() const
	{
		return UniqueId;
	}

	/** @returns true if this used to point to a InvalidatationRoot, but doesn't any more and has not been assigned or reset in the mean time. */
	bool IsStale() const
	{
		return InvalidationRoot != nullptr && GetInvalidationRoot() == nullptr;
	}

	SLATECORE_API FSlateInvalidationRoot* GetInvalidationRoot() const;

	FSlateInvalidationRoot* Advanced_GetInvalidationRootNoCheck() const
	{
		return InvalidationRoot;
	}

	bool operator==(const FSlateInvalidationRootHandle& Other) const
	{
		return UniqueId == Other.UniqueId;
	}

private:
	FSlateInvalidationRoot* InvalidationRoot;
	int32 UniqueId;
};