// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FRDGBuilder;
struct FDisplayClusterShaderParameters_TransformTexture;


/**
 * Encapsulates the texture transformation implementation
 */
class FDisplayClusterShadersTransformTexture
{
public:

	/** Adds a texture transformation pass with the specified parameters */
	static void AddTransformTexturePass(FRDGBuilder& GraphBuilder, const FDisplayClusterShaderParameters_TransformTexture& Parameters);

	/** Creates output texture based on the requested transformation */
	static void CreateOutputTexture(FRDGBuilder& GraphBuilder, const FDisplayClusterShaderParameters_TransformTexture& Parameters);

	/** Finds output texture size according to the input data */
	static FIntPoint GetOutputTextureSize(const FDisplayClusterShaderParameters_TransformTexture& Parameters);

	/** Returns transformation matrix according to the input data */
	static FVector4f GetTransformationMatrix(const FDisplayClusterShaderParameters_TransformTexture& Parameters);
};
