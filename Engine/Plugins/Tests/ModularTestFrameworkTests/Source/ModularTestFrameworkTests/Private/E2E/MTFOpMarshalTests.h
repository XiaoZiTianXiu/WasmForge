// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularTest.h"

#include "MTFOpMarshalTests.generated.h"

USTRUCT()
struct FMTFOpMarshal_DefaultStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Number = 0;

	UPROPERTY()
	FString Text;

	UPROPERTY()
	TArray<int32> Numbers;
};

USTRUCT()
struct FMTFOpMarshal_HandRolledStruct
{
	GENERATED_BODY()

	int32 First = 0;
	FString Second;
	double Third = 0.0;

	bool Serialize(FArchive& Ar)
	{
		Ar << First;
		Ar << Second;
		Ar << Third;
		return true;
	}
};

template <>
struct TStructOpsTypeTraits<FMTFOpMarshal_HandRolledStruct> : public TStructOpsTypeTraitsBase2<FMTFOpMarshal_HandRolledStruct>
{
	enum
	{
		WithSerializer = true,
	};
};

UCLASS()
class UMTFOpMarshal_PrimitiveRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_EngineTypeRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_ContainerRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_RefTypeRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_UStructDefaultRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_UStructHandRolledRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_ArgsTupleRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_ActorHandleRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_EmptyContainerRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFOpMarshal_NegativePath : public UModularTest
{
	GENERATED_BODY()

public:
	void RunTest_Implementation(UModularTestSuite* Suite) override;
};
