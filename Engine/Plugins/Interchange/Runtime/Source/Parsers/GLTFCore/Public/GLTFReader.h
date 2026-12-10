// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GLTFLogger.h"

#include "CoreMinimal.h"

#define UE_API GLTFCORE_API

class FJsonObject;

namespace GLTF
{
	struct FAsset;
	struct FMesh;
	struct FPrimitive;
	struct FTextureMap;
	struct FMaterial;
	class FBinaryFileReader;
	class FExtensionsHandler;

	class FFileReader : public FBaseLogger
	{
	public:
		UE_API FFileReader();
		UE_API ~FFileReader();

		/**
		 * Loads the contents of a glTF file into the given asset.
		 *
		 * @param InFilePath - disk file path
		 * @param bInLoadImageData - if false then doesn't loads the data field of FImage
		 * @param bInLoadMetadata - load extra asset metadata
		 * images from a disk path, images from data sources will always be loaded.
		 * @param OutAsset - asset data destination
		 */
		UE_API void ReadFile(const FString& InFilePath, bool bInLoadImageData, bool bInLoadMetadata, GLTF::FAsset& OutAsset);

		/**
		 * Parse a binary glTF (GLB) directly from a memory buffer. GLB-only -- the JSON-from-disk
		 * path is unsupported here. Used by runtime systems that receive the buffer from a
		 * non-file source.
		 *
		 * @param GlbBuffer        Raw GLB bytes (must include the 12-byte header). Must remain
		 *                         valid for the duration of this call -- the buffer is referenced,
		 *                         not copied.
		 * @param DebugName        Logged in error/diagnostic messages; no semantic role.
		 * @param bInLoadImageData Parity with ReadFile; passes through to internal setup.
		 * @param bInLoadMetadata  Parity with ReadFile; passes through to internal setup.
		 * @param OutAsset         Asset data destination.
		 * @return true on successful parse, false on any error.
		 */
		UE_API bool ReadFromBuffer(TConstArrayView<uint8> GlbBuffer, const FString& DebugName,
			bool bInLoadImageData, bool bInLoadMetadata, GLTF::FAsset& OutAsset);

	private:
		void LoadMetadata(GLTF::FAsset& Asset);
		void ImportAsset(const FString& FilePath, bool bInLoadImageData, GLTF::FAsset& Asset);
		void AllocateExtraData(const FString& InResourcesPath, bool bInLoadImageData, TArray64<uint8>& OutExtraData);

		void SetupBuffer(const FJsonObject& Object, const FString& Path);
		void SetupBufferView(const FJsonObject& Object) const;
		void SetupAccessor(const FJsonObject& Object) const;
		void SetupMorphTarget(const FJsonObject& Object, GLTF::FPrimitive& Primitive, const bool bMeshQuantized) const;
		void SetupPrimitive(const FJsonObject& Object, GLTF::FMesh& Mesh, const bool bMeshQuantized, const uint32& PrimitiveIndex) const;
		void SetupMesh(const FJsonObject& Object, const bool bMeshQuantized) const;

		void SetupScene(const FJsonObject& Object) const;
		void SetupNode(const FJsonObject& Object) const;
		void SetupCamera(const FJsonObject& Object) const;
		void SetupAnimation(const FJsonObject& Object) const;
		void SetupSkin(const FJsonObject& Object) const;

		void SetupImage(const FJsonObject& Object, const FString& Path, bool bInLoadImageData);
		void SetupSampler(const FJsonObject& Object) const;
		void SetupTexture(const FJsonObject& Object) const;
		void SetupMaterial(const FJsonObject& Object) const;

		template <typename SetupFunc>
		bool SetupObjects(uint32 ObjectCount, const TCHAR* FieldName, SetupFunc Func) const;
		void SetupUsedSkins() const;
		void SetupNodesType() const;

		void GenerateInverseBindPosesPerSkinIndices() const; //Per node
		void GenerateLocalBindPosesPerSkinIndices() const; //Per node
		void SetLocalBindPosesForJoints() const; //Per node

		void BuildParentJointIndices() const;
		void BuildParentIndices(int32 ParentNodeIndex, int32 DirectParentJointIndex, int32 CurrentNodeIndex) const;
		int32 FindRootJointIndex(int32 CurrentNodeIndex) const;

		//Sets the Node Types to Joint for Nodes that were not marked Joint in Skins, however they have descendant and ancestor both in Skins.
		void FixNodeTypesForIndirectJoints() const;
		void BuildRootJoints() const;

		void ResolveConflictingTextures();
	private:
		bool CheckForErrors(int32 StartIndex = 0) const;

		uint32 BufferCount;
		uint32 BufferViewCount;
		uint32 ImageCount;

		TSharedPtr<FJsonObject>  JsonRoot;
		FString                        JsonBuffer;
		TUniquePtr<FBinaryFileReader>  BinaryReader;
		TUniquePtr<FExtensionsHandler> ExtensionsHandler;

		// Each mesh has its own primitives array.
		// Each primitive refers to the asset's global accessors array.
		GLTF::FAsset* Asset;

		// Current offset for extra data buffer.
		uint8* CurrentBufferOffset;
	};

}  // namespace GLTF

#undef UE_API
