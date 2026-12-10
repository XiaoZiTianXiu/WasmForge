// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Includes
#include "UObject/ObjectMacros.h"
#include "UnitTest.h"

#include "PackedVectorTest.generated.h"


/**
 * Basic unit test for WritePackedValue and ReadPackedValue
 */
UCLASS()
class UPackedVectorTest : public UUnitTest
{
	GENERATED_UCLASS_BODY()

private:
	virtual bool ExecuteUnitTest() override;

	bool ExecuteFloatTest(TMap<FString,bool>& TestResults);
	bool ExecuteDoubleTest(TMap<FString,bool>& TestResults);
	bool ExecuteWriteDoubleReadFloatTest(TMap<FString,bool>& TestResults);
	bool ExecuteWriteFloatReadDoubleTest(TMap<FString,bool>& TestResults);
	void VerifyTestResults(const TMap<FString,bool>& TestResults);
};
