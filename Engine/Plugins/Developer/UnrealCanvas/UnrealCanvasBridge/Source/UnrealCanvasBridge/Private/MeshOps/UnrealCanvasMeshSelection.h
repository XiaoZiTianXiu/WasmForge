// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GeometryScript/GeometryScriptSelectionTypes.h"
#include "UObject/Object.h"

#include "UnrealCanvasMeshSelection.generated.h"

/**
 * A selection a mesh op made (RunMeshOps), kept in the editor so a later call
 * can use it. A GeometryScript selection cannot be serialized, so calls pass
 * this object's path instead. It names elements of one mesh, read one way:
 * a call may apply it only to that mesh.
 */
UCLASS(Transient)
class UUnrealCanvasMeshSelection : public UObject
{
	GENERATED_BODY()

public:
	FGeometryScriptMeshSelection Selection;

	/** SHA-256 of the .glb the selection's mesh was read from. */
	FString MeshHash;

	/** How that mesh was read ("sidecar" or "glb"). Element IDs differ between the two. */
	FString Source;

	/** Hash of the selection's type, element IDs and MeshHash: its identity for caches. */
	FString ContentHash;
};
