// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeSkeletalMeshCollapseMeshSections.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeSkeletalMeshCollapseMeshSections)


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


FText UCONodeSkeletalMeshCollapseMeshSections::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("SkeletalMeshCollapseMeshSections_NodeTitle", "Skeletal Mesh Collapse Mesh Sections");
}


FLinearColor UCONodeSkeletalMeshCollapseMeshSections::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}


FText UCONodeSkeletalMeshCollapseMeshSections::GetTooltipText() const
{
	return LOCTEXT("SkeletalMeshCollapseMeshSections_Tooltip", "Merges the sections of the input Skeletal Mesh that use the same Material.\n\n"
		"Since the merged sections depend on the Materials, changing any parameter that affects the Materials of the input Skeletal Mesh regenerates its geometry, not only its Materials.");
}


void UCONodeSkeletalMeshCollapseMeshSections::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	SkeletalMeshPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);

	OutputPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}

#undef LOCTEXT_NAMESPACE
