// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"

class UStaticMesh;

namespace OpenXRRenderModel
{
	struct FGlbInput
	{
		TConstArrayView<uint8> Gltf;
		FString                DebugName;
		// Applied to positions/normals/tangents AFTER the glTF→UE conversion.
		FTransform             UeOffset = FTransform::Identity;
	};

	// One descriptor per polygon group of the built mesh, in polygon-group order — descriptor
	// index equals the eventual FStaticMaterial slot index.
	struct FGltfMaterialDesc
	{
		FLinearColor   BaseColor               = FLinearColor::White;
		float          Metallic                = 0.0f;
		float          Roughness               = 0.5f;
		FLinearColor   Emissive                = FLinearColor::Black;
		FName          SlotName;

		// Copied out of GLTFCore's FAsset because the reader is destroyed before the caller
		// consumes this descriptor.
		TArray<uint8>  BaseColorTextureBytes;
	};

	// Single-input variant — kept for tests; production uses the composite variant.
	UStaticMesh* BuildTransientStaticMesh(TConstArrayView<uint8> GltfBuffer, const FString& DebugName);

	// Composes multiple GLB buffers into one transient mesh. OutMaterials is APPENDED with one
	// descriptor per polygon group; descriptor index == final FStaticMaterial slot index.
	UStaticMesh* BuildCompositeTransientStaticMesh(
		TConstArrayView<FGlbInput> Inputs,
		const FString& CompositeDebugName,
		TArray<FGltfMaterialDesc>& OutMaterials);
}
