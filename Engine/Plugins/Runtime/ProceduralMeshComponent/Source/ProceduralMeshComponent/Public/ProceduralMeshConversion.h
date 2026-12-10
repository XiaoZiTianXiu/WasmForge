// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

struct FMeshDescription;

class UProceduralMeshComponent;

FMeshDescription
PROCEDURALMESHCOMPONENT_API
BuildMeshDescription( UProceduralMeshComponent* ProcMeshComp );

void
PROCEDURALMESHCOMPONENT_API
MeshDescriptionToProcMesh( const FMeshDescription& MeshDescription, UProceduralMeshComponent* ProcMeshComp );
