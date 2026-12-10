// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonAsset.h"

void FGLTFJsonAsset::WriteObject(IGLTFJsonWriter& Writer) const
{
	Writer.Write(TEXT("version"), Version);

	if (!Generator.IsEmpty())
	{
		Writer.Write(TEXT("generator"), Generator);
	}

	if (!Copyright.IsEmpty())
	{
		Writer.Write(TEXT("copyright"), Copyright);
	}
}
