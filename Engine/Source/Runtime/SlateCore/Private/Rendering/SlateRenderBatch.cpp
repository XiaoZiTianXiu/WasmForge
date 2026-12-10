// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rendering/SlateRenderBatch.h"
#include "Rendering/DrawElements.h"
#include "Rendering/DrawElementPayloads.h"
#include "Rendering/ElementBatcher.h"
#include "Textures/SlateShaderResource.h"

FSlateRenderBatch::FSlateRenderBatch(
	int32 InLayer,
	const FShaderParams& InShaderParams,
	const FSlateShaderResource* InResource,
	ESlateDrawPrimitive InPrimitiveType,
	ESlateShader InShaderType,
	ESlateDrawEffect InDrawEffects,
	ESlateBatchDrawFlag InDrawFlags,
	int8 InSceneIndex,
	FSlateVertexArray* InSourceVertexArray,
	FSlateIndexArray* InSourceIndexArray,
	int32 InVertexOffset,
	int32 InIndexOffset) 
	: ShaderParams(InShaderParams)
	, DynamicOffset(EForceInit::ForceInitToZero)
	, ClippingState(nullptr)
	, ShaderResource(InResource)
	, InstanceData(nullptr)
	, SourceVertices(InSourceVertexArray)
	, SourceIndices(InSourceIndexArray)
	, CustomDrawer(nullptr)
	, LayerId(InLayer)
	, VertexOffset(InVertexOffset)
	, IndexOffset(InIndexOffset)
	, NumVertices(0)
	, NumIndices(0)
	, NextBatchIndex(INDEX_NONE)
	, InstanceCount(0)
	, InstanceOffset(0)
	, DrawFlags(InDrawFlags)
	, ShaderType(InShaderType)
	, DrawPrimitiveType(InPrimitiveType)
	, DrawEffects(InDrawEffects)
	, CachedUsedPostBuffers(ESlatePostRT::None)
	, SceneIndex(InSceneIndex)
	, bIsMergable(true)
	, bIsMerged(false)
{
	check(ShaderResource == nullptr || !ShaderResource->Debug_IsDestroyed());
}
