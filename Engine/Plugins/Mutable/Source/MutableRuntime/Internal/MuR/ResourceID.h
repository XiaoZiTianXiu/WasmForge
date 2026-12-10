// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MemoryCounters.h"
#include "MuR/Registry.h"
#include "MuR/Operations.h"


namespace UE::Mutable::Private
{
	// Image
	struct FGeneratedImageKey
	{
		FOperation::ADDRESS Address = 0;

		TMemoryTrackedArray<uint8> ParameterValuesBlob;

		bool operator==(const FGeneratedImageKey&) const = default;
	};
	
	struct FGeneratedImageData
	{
	};
	
	MUTABLERUNTIME_API uint32 GetTypeHash(const FGeneratedImageKey& Key);

	typedef TRegistry<FGeneratedImageKey, FGeneratedImageData>::FHandle FImageId;

	typedef TRegistry<FGeneratedImageKey, FGeneratedImageData> FImageIdRegistry;

	MUTABLERUNTIME_API uint32 GetTypeHashPersistent(const FImageId& Id);

	// Material
	struct FGeneratedMaterialKey
	{
		FOperation::ADDRESS Address = 0;

		TMemoryTrackedArray<uint8> ParameterValuesBlob;

		bool operator==(const FGeneratedMaterialKey&) const = default;
	};
	
	struct FGeneratedMaterialData
	{
	}; 
	
	MUTABLERUNTIME_API uint32 GetTypeHash(const FGeneratedMaterialKey& Key);
	
	typedef TRegistry<FGeneratedMaterialKey, FGeneratedMaterialData>::FHandle FMaterialId;

	typedef TRegistry<FGeneratedMaterialKey, FGeneratedMaterialData> FMaterialIdRegistry;

	MUTABLERUNTIME_API uint32 GetTypeHashPersistent(const FMaterialId& Id);


	// SkeletalMesh
	struct FGeneratedSkeletalMeshKey
	{
		FOperation::ADDRESS Address = 0;

		TMemoryTrackedArray<uint8> ParameterValuesBlob;

		bool operator==(const FGeneratedSkeletalMeshKey&) const = default;
	};

	struct FGeneratedSkeletalMeshData
	{
	};
	
	MUTABLERUNTIME_API uint32 GetTypeHash(const FGeneratedSkeletalMeshKey& Key);
	
	typedef TRegistry<FGeneratedSkeletalMeshKey, FGeneratedSkeletalMeshData>::FHandle FSkeletalMeshId;

	typedef TRegistry<FGeneratedSkeletalMeshKey, FGeneratedSkeletalMeshData> FSkeletalMeshIdRegistry;

	MUTABLERUNTIME_API uint32 GetTypeHashPersistent(const FSkeletalMeshId& Id);


	// SkeletalMesh geometry
	struct FGeneratedSkeletalMeshGeometryKey
	{
		FOperation::ADDRESS Address = 0;

		TMemoryTrackedArray<uint8> ParameterValuesBlob;

		bool operator==(const FGeneratedSkeletalMeshGeometryKey&) const = default;
	};

	struct FGeneratedSkeletalMeshGeometryData
	{
	};

	MUTABLERUNTIME_API uint32 GetTypeHash(const FGeneratedSkeletalMeshGeometryKey& Key);

	typedef TRegistry<FGeneratedSkeletalMeshGeometryKey, FGeneratedSkeletalMeshGeometryData>::FHandle FSkeletalMeshGeometryId;

	typedef TRegistry<FGeneratedSkeletalMeshGeometryKey, FGeneratedSkeletalMeshGeometryData> FSkeletalMeshGeometryIdRegistry;

	MUTABLERUNTIME_API uint32 GetTypeHashPersistent(const FSkeletalMeshGeometryId& Id);


	// AnimClass
	struct FGeneratedAnimClassKey
	{
		FOperation::ADDRESS Address = 0;

		TMemoryTrackedArray<uint8> ParameterValuesBlob;

		bool operator==(const FGeneratedAnimClassKey&) const = default;
	};

	struct FGeneratedAnimClassData
	{
	};

	MUTABLERUNTIME_API uint32 GetTypeHash(const FGeneratedAnimClassKey& Key);

	typedef TRegistry<FGeneratedAnimClassKey, FGeneratedAnimClassData>::FHandle FAnimClassId;

	typedef TRegistry<FGeneratedAnimClassKey, FGeneratedAnimClassData> FAnimClassIdRegistry;

	MUTABLERUNTIME_API uint32 GetTypeHashPersistent(const FAnimClassId& Id);
}
