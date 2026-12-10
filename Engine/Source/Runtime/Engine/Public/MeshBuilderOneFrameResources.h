// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneManagement.h"

class FMeshBuilderOneFrameResources : public FOneFrameResource
{
public:
	class FPooledDynamicMeshVertexBuffer* VertexBuffer = nullptr;
	class FPooledDynamicMeshIndexBuffer* IndexBuffer = nullptr;
	class FPooledDynamicMeshVertexFactory* VertexFactory = nullptr;
	class FDynamicMeshPrimitiveUniformBuffer* PrimitiveUniformBuffer = nullptr;
	virtual ENGINE_API ~FMeshBuilderOneFrameResources();

	inline bool IsValidForRendering() 
	{
		return VertexBuffer && IndexBuffer && PrimitiveUniformBuffer && VertexFactory;
	}
};
