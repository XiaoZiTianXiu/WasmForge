// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeSkeletalMeshVariation.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"


FName UCONodeSkeletalMeshVariation::GetCategory() const
{
	return UEdGraphSchema_CustomizableObject::PC_SkeletalMesh;
}

