// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosVDExtractedGeometryDataHandle.h"

#include "Chaos/ImplicitObject.h"

void FChaosVDExtractedGeometryDataHandle::SetGeometryKey(const uint32 Key)
{
	GeometryKey = Key;
}

FName FChaosVDExtractedGeometryDataHandle::GetTypeName() const
{
	using namespace Chaos;

	static FName InvalidName = TEXT("Invalid");

	return ImplicitObject ? GetImplicitObjectTypeName(GetInnerType(ImplicitObject->GetType())) : InvalidName;
}
