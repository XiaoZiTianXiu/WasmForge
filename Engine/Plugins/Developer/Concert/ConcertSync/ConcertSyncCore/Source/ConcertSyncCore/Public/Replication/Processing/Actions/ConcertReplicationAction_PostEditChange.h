// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertReplicationAction.h"
#include "UObject/Object.h"
#include "ConcertReplicationAction_PostEditChange.generated.h"

/** Calls PostEditChange on the object. */
USTRUCT(DisplayName = "Post Edit Change")
struct FConcertReplicationAction_PostEditChange : public FConcertReplicationAction
{
	GENERATED_BODY()

	virtual void Apply(const UE::ConcertSyncCore::FReplicationActionArgs& InArgs) const override
	{
#if WITH_EDITOR
		InArgs.Object->PostEditChange();
#endif
	}
};
