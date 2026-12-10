// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/ManagedPointer.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Tasks/Task.h"

namespace UE::Mutable::Private
{
	class FPhysicsBody;
	class FMesh;
	class FSkeletalMesh;
}

class UPhysicsAsset;
class USkeletalMesh;
class FSkeletalMeshLODRenderData;
class FMorphTargetVertexInfoBuffers;

namespace UnrealConversionUtils
{
	CUSTOMIZABLEOBJECT_API void SetMorphData(
			TNotNull<UE::Mutable::Private::FMesh*> Result, 
			TNotNull<const USkeletalMesh*> SkeletalMesh,
			int32 LODIndex, int32 SectionIndex, 
			uint32 SourceSectionBaseVertexIndex, uint32 SourceSectionNumVertices, uint32 SourceMeshNumVertices, 
			FMorphTargetVertexInfoBuffers* OptionalMorphTargetVertexBuffer,
			bool bHasMeshData);

	/**
	 * Converts a section of a USkeletalMesh LOD to a FMesh.
	 * @param ResultCallback - Called with the converted mesh. bError is true if the LOD data could not be read, in which case the mesh is incomplete.
	 * @return The task which upon completion ResultCallback will have been called.
	 */
	CUSTOMIZABLEOBJECT_API UE::Tasks::FTask ConvertSkeletalMeshFromRuntimeData(USkeletalMesh* SkeletalMesh, int32 BaseLODIndex, int32 BaseSectionIndex, int32 LODBias, uint8 ConversionFlags, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FMesh> Mesh, bool bError)> ResultCallback);

	/**
	 * Converts a LOD range of a USkeletalMesh to a FSkeletalMesh.
	 * @param SkeletalMesh - USkeletalMesh to convert.
	 * @param LODBegin - Begin of the LOD range to load.
	 * @param LODEnd - End of the LOD range to load.
	 * @param GeometryLODBegin - Begin of the LOD range for which the geometry will be loaded.
	 * @param GeometryLODEnd - End of the LOD rnage for which the geometry will be loaded.
	 * @param ConversionFlags - Flags used in the conversion to discard or modify some of the data. 
	 * @param ResultCallback - Called with the converted FSkeletalMesh. bError is true if the data of any LOD could not be read, in which case the mesh is incomplete.
	 * @return The task which upon completion ResultCallback will have been called.
	 */
	CUSTOMIZABLEOBJECT_API UE::Tasks::FTask ConvertSkeletalMeshFromRuntimeData(USkeletalMesh* SkeletalMesh, int32 LODBegin, int32 LODEnd, int32 GeometryLODBegin, int32 GeometryLODEnd, uint8 ConversionFlags, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FSkeletalMesh> Mesh, bool bError)> ResultCallback);

	TSharedPtr<UE::Mutable::Private::FPhysicsBody> MakePhysicsBodyFromAsset(UPhysicsAsset* Asset, const TArray<uint8>& BodySetupRelevancyMap);
	
	CUSTOMIZABLEOBJECT_API void PropagateBoneUsageFlagsThroughMeshPose(UE::Mutable::Private::FMesh& Mesh);

	CUSTOMIZABLEOBJECT_API UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FPhysicsBody> CreatePhysicsBodyForMesh(
		const UPhysicsAsset& PhysicsAsset,
		const UE::Mutable::Private::FMesh& Mesh);
}
