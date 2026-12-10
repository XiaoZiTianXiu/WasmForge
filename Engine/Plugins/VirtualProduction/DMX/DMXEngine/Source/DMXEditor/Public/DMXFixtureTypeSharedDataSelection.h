// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DMXFixtureTypeSharedDataSelection.generated.h"

class UDMXEntityFixtureType;


/** An Array of Fixture Types that supports a transaction history resp. undo / redo */
UCLASS()
class UDMXFixtureTypeSharedDataSelection
	: public UObject
{
	GENERATED_BODY()

public:
	/** The Fixture types being edited */
	UPROPERTY()
	TArray<TWeakObjectPtr<UDMXEntityFixtureType>> SelectedFixtureTypes;

	/** The Mode indices in the Selected Fixture Types currently being selected */
	UPROPERTY()
	TArray<int32> SelectedModeIndices;

	/** The Function indices in the Selected Fixture Types currently being selected  */
	UPROPERTY()
	TArray<int32> SelectedFunctionIndices;

	/** If true the Fixture Matrices in the currently seleccted Modes are selected */
	UPROPERTY()
	bool bFixtureMatrixSelected = false;
};
