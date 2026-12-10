// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/ResourceID.h"

#include "Hash/xxhash.h"


uint32 UE::Mutable::Private::GetTypeHash(const FGeneratedImageKey& Key)
{
	return HashCombineFast(Key.Address, static_cast<uint32>(FXxHash64::HashBuffer(Key.ParameterValuesBlob.GetData(), Key.ParameterValuesBlob.Num()).Hash));
}


uint32 UE::Mutable::Private::GetTypeHashPersistent(const FImageId& Id)
{
	if (const FGeneratedImageKey* Key = Id.GetKey())
	{
		return HashCombine(Key->Address, static_cast<uint32>(FXxHash64::HashBuffer(Key->ParameterValuesBlob.GetData(), Key->ParameterValuesBlob.Num()).Hash));
	}
	else
	{
		return 0;
	}
}


uint32 UE::Mutable::Private::GetTypeHash(const FGeneratedMaterialKey& Key)
{
	return HashCombineFast(Key.Address, static_cast<uint32>(FXxHash64::HashBuffer(Key.ParameterValuesBlob.GetData(), Key.ParameterValuesBlob.Num()).Hash));
}


uint32 UE::Mutable::Private::GetTypeHashPersistent(const FMaterialId& Id)
{
	if (const FGeneratedMaterialKey* Key = Id.GetKey())
	{
		return HashCombine(Key->Address, static_cast<uint32>(FXxHash64::HashBuffer(Key->ParameterValuesBlob.GetData(), Key->ParameterValuesBlob.Num()).Hash));
	}
	else
	{
		return 0;
	}
}


uint32 UE::Mutable::Private::GetTypeHash(const FGeneratedSkeletalMeshKey& Key)
{
	return HashCombineFast(Key.Address, static_cast<uint32>(FXxHash64::HashBuffer(Key.ParameterValuesBlob.GetData(), Key.ParameterValuesBlob.Num()).Hash));
}

uint32 UE::Mutable::Private::GetTypeHashPersistent(const FSkeletalMeshId& Id)
{
	if (const FGeneratedSkeletalMeshKey* Key = Id.GetKey())
	{
		return HashCombine(Key->Address, static_cast<uint32>(FXxHash64::HashBuffer(Key->ParameterValuesBlob.GetData(), Key->ParameterValuesBlob.Num()).Hash));
	}
	else
	{
		return 0;
	}
}

uint32 UE::Mutable::Private::GetTypeHash(const FGeneratedSkeletalMeshGeometryKey& Key)
{
	return HashCombineFast(Key.Address, static_cast<uint32>(FXxHash64::HashBuffer(Key.ParameterValuesBlob.GetData(), Key.ParameterValuesBlob.Num()).Hash));
}

uint32 UE::Mutable::Private::GetTypeHashPersistent(const FSkeletalMeshGeometryId& Id)
{
	if (const FGeneratedSkeletalMeshGeometryKey* Key = Id.GetKey())
	{
		return HashCombine(Key->Address, static_cast<uint32>(FXxHash64::HashBuffer(Key->ParameterValuesBlob.GetData(), Key->ParameterValuesBlob.Num()).Hash));
	}
	else
	{
		return 0;
	}
}

uint32 UE::Mutable::Private::GetTypeHash(const FGeneratedAnimClassKey& Key)
{
	return HashCombineFast(Key.Address, static_cast<uint32>(FXxHash64::HashBuffer(Key.ParameterValuesBlob.GetData(), Key.ParameterValuesBlob.Num()).Hash));
}

uint32 UE::Mutable::Private::GetTypeHashPersistent(const FAnimClassId& Id)
{
	if (const FGeneratedAnimClassKey* Key = Id.GetKey())
	{
		return HashCombine(Key->Address, static_cast<uint32>(FXxHash64::HashBuffer(Key->ParameterValuesBlob.GetData(), Key->ParameterValuesBlob.Num()).Hash));
	}
	else
	{
		return 0;
	}
}
