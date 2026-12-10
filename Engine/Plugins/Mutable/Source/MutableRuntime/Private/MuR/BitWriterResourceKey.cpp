// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BitWriterResourceKey.h"

#include "UObject/ObjectPtr.h"


FBitWriterResourceKey::FBitWriterResourceKey(int64 InMaxBits, bool AllowResize): FBitWriter(InMaxBits, AllowResize)
{
}


FArchive& FBitWriterResourceKey::operator<<(FObjectPtr& Value)
{
	Serialize(Value.Get(), sizeof(UObject*));
	return *this;
}
