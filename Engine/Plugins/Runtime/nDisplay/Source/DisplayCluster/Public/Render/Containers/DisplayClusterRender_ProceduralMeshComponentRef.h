// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Misc/DisplayClusterObjectRef.h"

class UProceduralMeshComponent;

class DISPLAYCLUSTER_API FDisplayClusterRender_ProceduralMeshComponentRef
	: public FDisplayClusterSceneComponentRef
{
public:
	FDisplayClusterRender_ProceduralMeshComponentRef()
		: FDisplayClusterSceneComponentRef()
	{ }

	FDisplayClusterRender_ProceduralMeshComponentRef(const FDisplayClusterRender_ProceduralMeshComponentRef& In)
		: FDisplayClusterSceneComponentRef(In)
		, bIsProceduralMeshGeometryDirty(In.bIsProceduralMeshGeometryDirty)
	{ }

	// Get or find the referenced ProceduralMesh component
	UProceduralMeshComponent* GetOrFindProceduralMeshComponent() const;

	bool SetProceduralMeshComponentRef(UProceduralMeshComponent* InProceduralMeshComponent);
	void ResetProceduralMeshComponentRef();

	bool IsProceduralMeshGeometryDirty() const;
	void MarkProceduralMeshGeometryDirty() const;
	void ResetProceduralMeshGeometryDirty() const;

private:
	mutable bool bIsProceduralMeshGeometryDirty = false;
};
