// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeSkeletalMeshClampLODs.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeSkeletalMeshClampLODs)


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


static_assert(MUTABLE_MAX_LOD_INDEX == 14, "Update the ClampMax and UIMax metadata of UCONodeSkeletalMeshClampLODs::MinLOD and MaxLOD, which cannot use the macro.");


FText UCONodeSkeletalMeshClampLODs::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("SkeletalMeshClampLODs_NodeTitle", "Skeletal Mesh Clamp LODs");
}


FLinearColor UCONodeSkeletalMeshClampLODs::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}


FText UCONodeSkeletalMeshClampLODs::GetTooltipText() const
{
	return LOCTEXT("SkeletalMeshClampLODs_Tooltip", "Clamps LODs of the input Skeletal Mesh to [Min - Max] LOD range, both included. ");
}


void UCONodeSkeletalMeshClampLODs::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	SkeletalMeshPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);

	OutputPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}

#undef LOCTEXT_NAMESPACE
