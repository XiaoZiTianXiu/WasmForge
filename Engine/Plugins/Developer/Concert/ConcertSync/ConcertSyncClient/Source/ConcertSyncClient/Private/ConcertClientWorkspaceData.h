// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ConcertClientWorkspaceData.generated.h"

/**
 * Client workspace data associated with a specific
 * session that persist between connections.
 */
USTRUCT()
struct FConcertClientWorkspaceData
{
	GENERATED_BODY()

	/** The session identifier that this client data is associated with. */
	UPROPERTY()
	FGuid SessionIdentifier;
};
