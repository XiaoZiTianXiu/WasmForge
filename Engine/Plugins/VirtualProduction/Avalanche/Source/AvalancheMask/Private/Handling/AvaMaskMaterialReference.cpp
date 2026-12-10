// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaMaskMaterialReference.h"
#include "UObject/Object.h"

FString FAvaMaskMaterialReference::ToString() const
{
	const UObject* const Object = GetObject();
	if (!Object)
	{
		return TEXT("(Invalid Reference)");
	}

	if (Index == INDEX_NONE)
	{
		return Object->GetName();
	}

	return FString::Printf(TEXT("%s [%d]"), *Object->GetName(), Index);
}

UObject* FAvaMaskMaterialReference::GetObject() const
{
	return ObjectWeak.Get();
}
