// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "Visual.generated.h"

/** The base class for elements in UMG: slots and widgets. */
UCLASS(DefaultToInstanced, MinimalAPI)
class UVisual : public UObject
{
	GENERATED_UCLASS_BODY()

public:
	UMG_API virtual void ReleaseSlateResources(bool bReleaseChildren);

	//~ Begin UObject Interface
	UMG_API virtual void BeginDestroy() override;
	UMG_API virtual bool NeedsLoadForServer() const override;
	//~ End UObject Interface

private:
	// Hide this to avoid confusion with UI selection state
	using UObject::IsSelected;
};
