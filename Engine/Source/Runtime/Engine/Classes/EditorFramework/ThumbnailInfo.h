// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * A base class for the helper object that holds thumbnail information an asset.
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "ThumbnailInfo.generated.h"

UCLASS(MinimalAPI)
class UThumbnailInfo : public UObject
{
	GENERATED_UCLASS_BODY()

	virtual bool IsEditorOnly() const { return true; }
};



