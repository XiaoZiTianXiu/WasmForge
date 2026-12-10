// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"

#include "MTFOpTrampolineTests.generated.h"

USTRUCT()
struct FMTFOpTrampoline_ResultStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Sum = 0;

	UPROPERTY()
	FString Tag;
};

UCLASS()
class UMTFOpTrampoline_VoidLambda : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpTrampoline_IntReturn : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpTrampoline_UStructReturn : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpTrampoline_NoArgs : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};
