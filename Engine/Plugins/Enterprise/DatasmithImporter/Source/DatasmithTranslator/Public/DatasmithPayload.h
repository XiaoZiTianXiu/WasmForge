// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DatasmithCloth.h"  // UE_DEPRECATED(5.5, "The experimental Cloth importer is no longer supported.")
#include "MeshDescription.h"


struct FDatasmithPayload
{
	TArray<class UDatasmithAdditionalData*> AdditionalData;
};


struct FDatasmithMeshElementPayload : public FDatasmithPayload
{
	TArray<FMeshDescription> LodMeshes;
	FMeshDescription CollisionMesh;
	TArray<FVector3f> CollisionPointCloud; // compatibility, favor the CollisionMesh member
};


/**
 * Describes a Cloth element payload, which is the actual data to be imported.
 */
struct UE_DEPRECATED(5.5, "The experimental Cloth importer is no longer supported.") FDatasmithClothElementPayload : public FDatasmithPayload
{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FDatasmithCloth Cloth;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
};


struct FDatasmithLevelSequencePayload : public FDatasmithPayload
{
// #ueent_todo: split element in metadata/payload
};
