// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CEClonerEffectorShared.h"
#include "CEEffectorModeBase.h"
#include "CEEffectorCancelMode.generated.h"

class UCEEffectorComponent;

/** Negates all effects applied on clones */
UCLASS(MinimalAPI, BlueprintType, Within=CEEffectorComponent)
class UCEEffectorCancelMode : public UCEEffectorModeBase
{
	GENERATED_BODY()

public:
	UCEEffectorCancelMode()
		: UCEEffectorModeBase(TEXT("Cancel"), static_cast<int32>(ECEClonerEffectorMode::Cancel))
	{}

protected:
	//~ Begin UCEEffectorModeBase
	virtual bool IsEffectSupported(TSubclassOf<UCEEffectorEffectBase> InEffectClass) const override;
	//~ End UCEEffectorModeBase
};
