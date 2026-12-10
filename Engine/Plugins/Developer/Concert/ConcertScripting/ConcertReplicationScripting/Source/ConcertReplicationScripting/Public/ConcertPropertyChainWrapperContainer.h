// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertPropertyChainWrapper.h"
#include "Containers/Array.h"
#include "ConcertPropertyChainWrapperContainer.generated.h"

/** Special array of property chains. Used to allow for detail customization. */
USTRUCT(BlueprintType, meta = (DisplayName = "Concert Property Chain Container"))
struct CONCERTREPLICATIONSCRIPTING_API FConcertPropertyChainWrapperContainer
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Concert|Replication")
	TArray<FConcertPropertyChainWrapper> PropertyChains;
};