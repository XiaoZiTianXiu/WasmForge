// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ModularTest.h"
#include "ModularTestSuite.h"
#include "ModularTestSelfTests_PassBoundary.generated.h"

// Asserts each -ModularTest.RunCount=N pass receives a fresh test UObject. Requires RunCount>=2.
UCLASS()
class USelfTest_RunCountResetsState : public UModularTest
{
	GENERATED_BODY()
public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;

private:
	bool bAlreadyRan = false;
};
