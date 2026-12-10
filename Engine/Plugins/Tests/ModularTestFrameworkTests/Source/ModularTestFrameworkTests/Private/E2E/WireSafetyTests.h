// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"

#include "E2E/MTFActorHandle.h"

#include "WireSafetyTests.generated.h"

class AActor;

USTRUCT()
struct FMTFWireSafety_TestPayload
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Value = 0;
};

// Bare UObject (not a handler) so BuildExpectedHandshake's GetDerivedClasses(UMTFServerOpHandler) won't pick this up; the walker is exercised directly via ValidateUFunctionWireSafety, never over the wire.
UCLASS()
class UMTFWireSafety_TargetClass : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	UObject* ReturnRawUObject();

	UFUNCTION()
	bool TakeRawUObject(UObject* Obj);

	UFUNCTION()
	bool TakeOutParam(UPARAM(ref) FMTFWireSafety_TestPayload& OutResult);

	UFUNCTION()
	bool TakeConstStruct(const FMTFWireSafety_TestPayload& InPayload);

	UFUNCTION()
	bool TakeSubclassOf(TSubclassOf<AActor> Cls);

	UFUNCTION()
	FActorHandle TakeAndReturnActorHandle(const FActorHandle& Handle);
};

UCLASS()
class UMTFWireSafety_RejectRawUObject : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFWireSafety_RejectOutParam : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};
