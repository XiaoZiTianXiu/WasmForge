// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularSpec.h"
#include "ModularTest.h"
#include "ModularTestSharedCompanionSelfTests.generated.h"

// Pins shared-companion ownership at the pure computation layer, where a mis-elected owner silently drops tests.
UCLASS()
class USelfTest_SharedCompanionClaims_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};
