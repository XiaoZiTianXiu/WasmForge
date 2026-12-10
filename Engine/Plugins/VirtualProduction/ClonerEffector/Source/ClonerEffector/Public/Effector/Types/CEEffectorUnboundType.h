// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CEClonerEffectorShared.h"
#include "CEEffectorTypeBase.h"
#include "CEEffectorUnboundType.generated.h"

UCLASS(MinimalAPI, BlueprintType, Within=CEEffectorComponent)
class UCEEffectorUnboundType : public UCEEffectorTypeBase
{
	GENERATED_BODY()

public:
	UCEEffectorUnboundType()
		: UCEEffectorTypeBase(TEXT("Unbound"), static_cast<int32>(ECEClonerEffectorType::Unbound))
	{}

protected:
	//~ Begin UCEEffectorTypeBase
	virtual void OnExtensionVisualizerDirty(int32 InDirtyFlags) override;
	//~ End UCEEffectorTypeBase
};
