// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Json/GLTFJsonObject.h"

struct IGLTFJsonIndexedObject : IGLTFJsonObject
{
	int32 Index;

protected:

	IGLTFJsonIndexedObject(int32 Index)
		: Index(Index)
	{
	}
};
