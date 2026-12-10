// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonMaterialVariant.h"
#include "Json/GLTFJsonMaterial.h"

void FGLTFJsonMaterialVariantMapping::WriteObject(IGLTFJsonWriter& Writer) const
{
	Writer.Write(TEXT("material"), Material);
	Writer.Write(TEXT("variants"), Variants);
}

void FGLTFJsonMaterialVariant::WriteObject(IGLTFJsonWriter& Writer) const
{
	Writer.Write(TEXT("name"), Name);
}
