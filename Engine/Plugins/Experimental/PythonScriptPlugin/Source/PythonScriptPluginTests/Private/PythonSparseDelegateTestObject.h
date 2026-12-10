// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/DelegateCombinations.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SparseDelegate.h"
#include "PythonSparseDelegateTestObject.generated.h"

DECLARE_DYNAMIC_MULTICAST_SPARSE_DELEGATE_OneParam(FPythonTestSparseDelegate, UPythonSparseDelegateTestObject, SparseDelegate, int32, Value);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPythonTestInlineDelegate, int32, Value);

/** Exercises native sparse storage independently of Python's broadcast implementation. */
UCLASS()
class UPythonSparseDelegateTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Python|Test")
	FPythonTestSparseDelegate SparseDelegate;

	UPROPERTY(BlueprintAssignable, Category = "Python|Test")
	FPythonTestInlineDelegate InlineDelegate;

	UPROPERTY(BlueprintReadOnly, Category = "Python|Test")
	int32 ReceivedValue = 0;

	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	void BroadcastSparse(int32 Value)
	{
		SparseDelegate.Broadcast(Value);
	}

	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	void BroadcastInline(int32 Value)
	{
		InlineDelegate.Broadcast(Value);
	}

	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	bool IsSparseBound() const
	{
		return SparseDelegate.IsBound();
	}

	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	void ClearSparse()
	{
		SparseDelegate.Clear();
	}

	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	void ReceiveValue(int32 Value)
	{
		ReceivedValue += Value;
	}

	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	void BindSparseNative()
	{
		SparseDelegate.AddDynamic(this, &UPythonSparseDelegateTestObject::ReceiveValue);
	}
};

