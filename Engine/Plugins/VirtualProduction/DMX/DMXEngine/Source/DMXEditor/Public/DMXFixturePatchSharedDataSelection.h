// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DMXFixturePatchSharedDataSelection.generated.h"

class UDMXEntityFixturePatch;


/** An Array of Fixture Patches that supports a transaction history resp. undo / redo */
UCLASS()
class UDMXFixturePatchSharedDataSelection
	: public UObject
{
	GENERATED_BODY()

public:
	/** Selected Fixture Patches */
	UPROPERTY()
	TArray<TWeakObjectPtr<UDMXEntityFixturePatch>> SelectedFixturePatches;

	/** Selected Universe */
	UPROPERTY()
	int32 SelectedUniverse = 1;
};
