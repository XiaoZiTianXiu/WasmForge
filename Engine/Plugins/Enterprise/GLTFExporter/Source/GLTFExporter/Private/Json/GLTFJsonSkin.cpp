// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonSkin.h"
#include "Json/GLTFJsonAccessor.h"
#include "Json/GLTFJsonNode.h"

void FGLTFJsonSkin::WriteObject(IGLTFJsonWriter& Writer) const
{
	if (!Name.IsEmpty())
	{
		Writer.Write(TEXT("name"), Name);
	}

	if (InverseBindMatrices != nullptr)
	{
		Writer.Write(TEXT("inverseBindMatrices"), InverseBindMatrices);
	}

	if (Skeleton != nullptr)
	{
		Writer.Write(TEXT("skeleton"), Skeleton);
	}

	if (Joints.Num() > 0)
	{
		Writer.Write(TEXT("joints"), Joints);
	}
}
