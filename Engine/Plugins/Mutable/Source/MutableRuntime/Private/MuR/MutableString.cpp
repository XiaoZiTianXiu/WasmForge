// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MuR/MutableString.h"


namespace UE::Mutable::Private 
{

	String::String( const FString& InValue)
	{
        Value = InValue;
	}


	TSharedPtr<String> String::Clone() const
	{
		TSharedPtr<String> Result = MakeShared<String>(Value);
		return Result;
	}


	int32 String::GetDataSize() const
	{
		return sizeof(String) + Value.GetAllocatedSize();
	}


	const FString& String::GetValue() const
	{
        return Value;
	}

}

