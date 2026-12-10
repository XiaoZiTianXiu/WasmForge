// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Text3DTypes.h"

class UMaterial;
class UMaterialInterface;
class UStaticMesh;
struct FText3DCachedMesh;

struct FText3DPolygonGroup
{
	int32 FirstVertex;
	int32 FirstTriangle;
};

using TText3DGroupList = TArray<FText3DPolygonGroup, TFixedAllocator<static_cast<int32>(EText3DGroupType::TypeCount)>>;

class FText3DGlyph
{
public:
	FText3DGlyph();

	void Build(FText3DCachedMesh& InMesh, EText3DMeshType InMeshType, UMaterialInterface* InDefaultMaterial);

	const FMeshDescription& GetMeshDescription() const;
	FMeshDescription& GetMeshDescription();
	FStaticMeshAttributes& GetStaticMeshAttributes();
	TText3DGroupList& GetGroups();

private:
	FMeshDescription MeshDescription;
	FStaticMeshAttributes StaticMeshAttributes;
	TText3DGroupList Groups;
};
