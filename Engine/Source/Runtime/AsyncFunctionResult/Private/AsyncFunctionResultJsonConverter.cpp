// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResultJsonConverter.h"

FName UE::AsyncFunctionResult::IAsyncFunctionResultJsonConverter::GetModularFeatureName()
{
	static const FName FeatureName(TEXT("AsyncFunctionResultJsonConverter"));
	return FeatureName;
}
