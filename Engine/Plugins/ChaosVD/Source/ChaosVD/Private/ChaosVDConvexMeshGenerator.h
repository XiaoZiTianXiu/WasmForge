// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Generators/MeshShapeGenerator.h"

namespace Chaos
{
	class FConvex;
}
;
/**
 * Generates an convex mesh with the smallest number of triangles possible 
 */
class FChaosVDConvexMeshGenerator : public UE::Geometry::FMeshShapeGenerator
{
public:

	/** Prepares the Mesh Generator so the Generate method can generate the desired Dynamic Mesh
	 * @param Convex shape data used to generate the dynamic mesh
	 */
	void GenerateFromConvex(const Chaos::FConvex& Convex);
	
	virtual FMeshShapeGenerator& Generate() override;

private:

	bool bIsGenerated = false; 
};

