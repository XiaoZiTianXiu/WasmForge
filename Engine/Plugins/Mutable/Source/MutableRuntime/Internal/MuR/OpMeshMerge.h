// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/ManagedPointer.h"

#define UE_API MUTABLERUNTIME_API 

namespace UE::Mutable::Private
{
	class FMesh;
	class FSkeleton;

	namespace OpMeshMergeMorphsInternal
	{
		uint32 ComputeMorphAllocationRequirementsInDwords(TConstArrayView<uint32> MorphHeaderData);
		void GetMorphDataOffsetAndSize(TConstArrayView<uint32> MorphHeaderData, uint32& OutDataOffset, uint32& OutDataSize);
	}

	/** Merge two meshes into one new mesh */
	void MeshMerge(FMesh* Result, const TManagedPtr<const FMesh>& First, const TManagedPtr<const FMesh>& Second, bool bMergeSurfaces);


	/** Merge two skeletons, OutRemappedOtherBoneIndices containts the map from bone in Other to bone in Base */
	UE_API void MergeSkeletons(FSkeleton& Base, const FSkeleton& Other, TArray<int32>& OutRemappedOtherBoneIndices);
}

#undef UE_API
