// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonObject.h"
#include "Json/GLTFJsonWriter.h"

void IGLTFJsonObject::WriteValue(IGLTFJsonWriter& Writer) const
{
	Writer.StartObject();
	WriteObject(Writer);
	Writer.EndObject();
}
