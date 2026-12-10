// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"

template <typename T>
class FMeshAttributesArray : public TArray<T>
{
public:

	using TArray<T>::TArray;
	using TArray<T>::operator=;

	friend uint32 GetTypeHash(const FMeshAttributesArray& AttributesArray)
	{
		uint32 Hash = GetTypeHash(AttributesArray.Num());
		for (const T& Attribute : AttributesArray)
		{
			Hash = HashCombine(Hash, GetTypeHash(Attribute));
		}
		return Hash;
	}
};