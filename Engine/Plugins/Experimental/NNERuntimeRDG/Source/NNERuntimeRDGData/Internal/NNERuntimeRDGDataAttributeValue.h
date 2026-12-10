// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NNERuntimeRDGDataAttributeValueTraits.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "UObject/Object.h"

#include "NNERuntimeRDGDataAttributeValue.generated.h"

USTRUCT()
struct FNNERuntimeRDGDataAttributeValue
{
	GENERATED_USTRUCT_BODY()

	FNNERuntimeRDGDataAttributeValue()
	{
		Type = ENNERuntimeRDGDataAttributeDataType::None;
	}

	template<typename T>
	explicit FNNERuntimeRDGDataAttributeValue(T InValue)
	{
		FMemoryWriter writer(Value, /*bIsPersitent =*/ true);
		writer << InValue;

		Type = TNNERuntimeRDGDataAttributeValueTraits<T>::GetType();
	}

	template<typename T>
	T GetValue() const
	{
		check((Type == TNNERuntimeRDGDataAttributeValueTraits<T>::GetType()));

		T Result;

		FMemoryReader Reader(Value, /*bIsPersitent =*/ true);
		Reader << Result;

		return Result;
	}

	ENNERuntimeRDGDataAttributeDataType GetType() const
	{
		return Type;
	}
	
private:
	
	UPROPERTY(VisibleAnywhere, Category = "Neural Network Inference")
	ENNERuntimeRDGDataAttributeDataType	Type;
	
	UPROPERTY(VisibleAnywhere, Category = "Neural Network Inference")
	TArray<uint8>			Value;
};