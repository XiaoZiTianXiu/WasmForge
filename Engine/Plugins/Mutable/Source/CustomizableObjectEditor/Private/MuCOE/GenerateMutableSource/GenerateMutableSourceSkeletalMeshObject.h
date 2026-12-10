// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodeSkeletalMesh.h"
#include "MuT/NodeSkeletalMeshMerge.h"
#include "MuT/NodeSkeletalMeshNew.h"
#include "MuT/NodeSkeletalMeshObjectParameter.h"
#include "MuT/NodeSkeletalMeshObjectReference.h"

struct FSourceSkeletalMeshObjectOptions;
class UCustomizableObjectNodeSkeletalMeshParameter;
class UCustomizableObjectNodeSkeletalMesh;
struct FMutableGraphGenerationContext;
class UEdGraphPin;

namespace UE::Mutable::Private
{
	Ptr<NodeSkeletalMeshObject> GenerateMutableSourceSkeletalMeshObject(const UEdGraphPin* Pin, FMutableGraphGenerationContext& GenerationContext, const FSourceSkeletalMeshObjectOptions& InOptions);
	
	Ptr<NodeSkeletalMeshObject> GenerateMutableSourceSkeletalMeshObjectParameter(const UCustomizableObjectNodeSkeletalMeshParameter& Node, FMutableGraphGenerationContext& GenerationContext);
	Ptr<NodeSkeletalMeshObject> GenerateMutableSourceSkeletalMeshObjectReference(const UCustomizableObjectNodeSkeletalMesh& Node, FMutableGraphGenerationContext& GenerationContext);
}
