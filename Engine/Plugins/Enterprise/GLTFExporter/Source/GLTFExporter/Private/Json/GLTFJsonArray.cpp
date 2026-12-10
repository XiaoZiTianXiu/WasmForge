// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonArray.h"
#include "Json/GLTFJsonWriter.h"

void IGLTFJsonArray::WriteValue(IGLTFJsonWriter& Writer) const
{
	Writer.StartArray();
	WriteArray(Writer);
	Writer.EndArray();
}
