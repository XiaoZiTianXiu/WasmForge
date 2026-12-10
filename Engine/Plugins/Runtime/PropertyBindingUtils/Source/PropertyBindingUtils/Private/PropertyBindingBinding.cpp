// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyBindingBinding.h"
#include "PropertyBindingDataView.h"
#include "PropertyBindingBindableStructDescriptor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PropertyBindingBinding)

FString UE::PropertyBinding::GetDescriptorAndPathAsString(const FPropertyBindingBindableStructDescriptor& InDescriptor
	, const FPropertyBindingPath& InPath)
{
	TStringBuilder<256> Result;

	Result << InDescriptor.ToString();

	if (!InPath.IsPathEmpty())
	{
		Result << TEXT(" ");
		Result << InPath.ToString();
	}

	return FString(Result);
}

FString FPropertyBindingBinding::ToString() const
{
	TStringBuilder<256> Result;
	Result << SourcePropertyPath.ToString();
	Result << TEXT(" --> ");
	Result << TargetPropertyPath.ToString();
	return FString(Result);
}
