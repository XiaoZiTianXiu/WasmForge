// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenerateMutableSource.h"
#include "MuT/NodeMaterial.h"
#include "MuT/NodeMaterialConvert.h"

class UEdGraphPin;
struct FMutableGraphGenerationContext;

/** Generates a new Material Convert for a Material Parameter node. Each call returns a new node, so image parameters
 * added by the caller only affect that break context. The Object is the cached Material Object parameter, so the runtime
 * parameter is only declared once.
 * @param Pin Material pin of the Material Parameter node.
 * @param GenerationContext The compilation context of the current compilation operation.
 * @return A pointer to the generated Mutable NodeMaterialConvert.
 */
UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMaterialConvert> GenerateMutableSourceMaterialParameter(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext);

// Add to this struct all the extra parameters that need to be passed to the GenerateMutableSourceMaterial function.
struct FGenerationMaterialOptions 
{
	// Node surface. Only needed for MeshSection nodes.
	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeSurfaceNew> SurfaceNode = nullptr;

	// Size of the reference Texture Size
	int32 ReferenceTextureSize = 0;
};

/** Convert a CustomizableObject Source Graph into a mutable source graph. */
UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeMaterial> GenerateMutableSourceMaterial(
	const UEdGraphPin* Pin,
	FMutableGraphGenerationContext& GenerationContext,
	const FGenerationMaterialOptions& GenerationOptions);

/** Generates an FGeneratedImageProperties from a Material Parameter and (if not null) its Reference Texture. */
FGeneratedImageProperties GenerateImageProperties(const UCustomizableObjectNode* Node, const UTexture2D* ReferenceTexture, const UE::Mutable::Private::FParameterKey& ImageKey, bool bIsPassthrough, FMutableGraphGenerationContext& GenerationContext);

// Generate additional nodes to generate a texture with the correct format and size.
UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeImage> GenerateMipMapAndFormatNodes(
	const UCustomizableObjectNode* Node,
	FMutableGraphGenerationContext& GenerationContext,
	UE::Mutable::Private::Ptr<UE::Mutable::Private::NodeImage> ImageNode,
	UTexture2D* ReferenceTexture);
