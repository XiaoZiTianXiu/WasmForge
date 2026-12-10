// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Module/UAFModuleInstanceComponent.h"
#include "SharedVariablesComponentTestTypes.generated.h"

// Module component for the Additional Components of a shared variable asset.
// NumBound counts how often a module instance binds the component.
USTRUCT(meta = (Hidden))
struct FUAFTestSharedVariablesModuleComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	inline static int32 NumBound = 0;

private:
	virtual void OnBindToInstance() override
	{
		++NumBound;
	}
};
