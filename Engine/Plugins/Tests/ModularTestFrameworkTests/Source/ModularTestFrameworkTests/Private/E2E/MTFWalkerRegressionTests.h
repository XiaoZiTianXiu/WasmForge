// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"

#include "E2E/MTFActorHandle.h"

#include "MTFWalkerRegressionTests.generated.h"

// Each wrapper exercises one walker false-positive case: TSubclassOf (FClassProperty exclusion)
// and STRUCT_SerializeNative-tagged nested struct (FActorHandle's wire layout is opaque).

USTRUCT()
struct FMTFWalker_TSubclassOfField
{
	GENERATED_BODY()

	UPROPERTY()
	TSubclassOf<UObject> ClassRef;
};

USTRUCT()
struct FMTFWalker_ContainsActorHandle
{
	GENERATED_BODY()

	UPROPERTY()
	FActorHandle Handle;
};

UCLASS()
class UMTFWalker_TSubclassOfFieldAccepted : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFWalker_ActorHandleWrapperAccepted : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};
