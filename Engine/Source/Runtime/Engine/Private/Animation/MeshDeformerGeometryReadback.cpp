// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/MeshDeformerGeometryReadback.h"
#include "MeshDescription.h"

FMeshDeformerGeometryReadbackRequest::~FMeshDeformerGeometryReadbackRequest()
{
	// Signal to the requester that the request was not successfully fulfilled
	
	if (MeshDescriptionCallback_AnyThread.IsSet())
	{
		if (!bMeshDescriptionHandled)
		{
			MeshDescriptionCallback_AnyThread(FMeshDescription());
		}
	}
	
	if (VertexDataArraysCallback_AnyThread.IsSet())
	{
		if (!bVertexDataArraysHandled)
		{
			VertexDataArraysCallback_AnyThread(FMeshDeformerGeometryReadbackVertexDataArrays());
		}
	}
}