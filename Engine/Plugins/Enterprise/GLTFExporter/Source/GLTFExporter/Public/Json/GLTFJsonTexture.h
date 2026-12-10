// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Json/GLTFJsonCore.h"

#define UE_API GLTFEXPORTER_API

struct FGLTFJsonTexture : IGLTFJsonIndexedObject
{
	FString Name;

	FGLTFJsonSampler* Sampler;

	FGLTFJsonImage* Source;

	UE_API virtual void WriteObject(IGLTFJsonWriter& Writer) const override;

protected:

	friend TGLTFJsonIndexedObjectArray<FGLTFJsonTexture, void>;

	FGLTFJsonTexture(int32 Index)
		: IGLTFJsonIndexedObject(Index)
		, Sampler(nullptr)
		, Source(nullptr)
	{
	}
};

#undef UE_API
