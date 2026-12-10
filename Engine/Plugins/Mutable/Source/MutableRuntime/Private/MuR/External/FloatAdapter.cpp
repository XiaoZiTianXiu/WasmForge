// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/External/FloatAdapter.h"


namespace UE::Mutable
{
	FFloatAdapter::FFloatAdapter(const FFloatAdapter& Other)
	{
		Value = Other.Value;
	}

	
	FFloatAdapter& FFloatAdapter::operator=(const FFloatAdapter& Other)
	{
		Value = Other.Value;
		return *this;
	}


	float FFloatAdapter::GetValue() const
	{
		return Value;
	}


	void FFloatAdapter::SetValue(float InValue)
	{
		Value = InValue;
	}
}
