// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


struct FConversionToMeshDescriptionOptions
{
public:
	/** Should triangle groups be transferred to MeshDescription via custom PolyTriGroups attribute */
	bool bSetPolyGroups = true;
	
	/** When transferring triangle groups, prefer converting them to actual polygons instead of an attribute 
	 *  Only valid if bSetPolyGroups is true.
	 */
	bool bSetTriangleGroupsAsPolygons = false;

	/** Should Positions of vertices in MeshDescription be updated */
	bool bUpdatePositions = true;

	/** Should normals of MeshDescription be updated, if available and relevant */
	bool bUpdateNormals = true;

	/** Should Tangents and BiTangentSign of MeshDescription be updated, if available and relevant */
	bool bUpdateTangents = false;

	/** Should UVs of MeshDescription be updated, if available and relevant */
	bool bUpdateUVs = false;

	/** Should Vertex Colors of MeshDescription be updated, if available and relevant */
	bool bUpdateVtxColors = false;

	/** Should Vertex Colors of MeshDescription be transformed from SRGB to Linear */
	bool bTransformVtxColorsSRGBToLinear = true;

	/** Should the mesh be put back in the original non-manifold state, if the information is present */
	bool bConvertBackToNonManifold = false;

	/** Should normal seams be tagged as hard edges in the mesh description */
	bool bSetHardEdgesFromNormalSeams = true;

	/** If non-negative, sets the max valid material ID to assign -- IDs higher than this will be reset to 0. Ignored if negative. */
	int32 MaxValidMaterialID = INDEX_NONE;

	//
	// utility functions for common configuration cases
	//

	void SetToVertexColorsOnly()
	{
		bSetPolyGroups = bUpdatePositions = bUpdateNormals = bUpdateTangents = bUpdateUVs = false;
		bUpdateVtxColors = true;
	}
};
