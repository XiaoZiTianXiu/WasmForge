// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Json/GLTFJsonScene.h"
#include "Json/GLTFJsonNode.h"

void FGLTFJsonScene::WriteObject(IGLTFJsonWriter& Writer) const
{
	if (!Name.IsEmpty())
	{
		Writer.Write(TEXT("name"), Name);
	}

	if (Nodes.Num() > 0)
	{
		Writer.Write(TEXT("nodes"), Nodes);
	}
}
