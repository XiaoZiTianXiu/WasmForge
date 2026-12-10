// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Json/GLTFJsonValue.h"

#define UE_API GLTFEXPORTER_API

struct IGLTFJsonObject : IGLTFJsonValue
{
	UE_API virtual void WriteValue(IGLTFJsonWriter& Writer) const override final;

	virtual void WriteObject(IGLTFJsonWriter& Writer) const = 0;
};

#undef UE_API
