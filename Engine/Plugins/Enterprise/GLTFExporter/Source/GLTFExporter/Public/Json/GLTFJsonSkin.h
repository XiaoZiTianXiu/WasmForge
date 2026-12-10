// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Json/GLTFJsonCore.h"

#define UE_API GLTFEXPORTER_API

struct FGLTFJsonSkin : IGLTFJsonIndexedObject
{
	FString Name;

	FGLTFJsonAccessor* InverseBindMatrices;
	FGLTFJsonNode* Skeleton;

	TArray<FGLTFJsonNode*> Joints;

	UE_API virtual void WriteObject(IGLTFJsonWriter& Writer) const override;

protected:

	friend TGLTFJsonIndexedObjectArray<FGLTFJsonSkin, void>;

	FGLTFJsonSkin(int32 Index)
		: IGLTFJsonIndexedObject(Index)
		, InverseBindMatrices(nullptr)
		, Skeleton(nullptr)
	{
	}
};

#undef UE_API
