// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "CameraVariableCollection.generated.h"

class UCameraVariableAsset;

/**
 * An asset that represents a collection of camera variables.
 */
UCLASS(MinimalAPI)
class UCameraVariableCollection : public UObject
{
	GENERATED_BODY()

public:

	UCameraVariableCollection(const FObjectInitializer& ObjectInit);

protected:

	// UObject interface
	virtual void PostLoad() override;

private:

#if WITH_EDITOR
	void CleanUpStrayObjects();
#endif

public:

	/** The variables in this collection. */
	UPROPERTY()
	TArray<TObjectPtr<UCameraVariableAsset>> Variables;
};

