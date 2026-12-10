// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/Nodes/CONodeSkeletalMeshRemapUVs.h"

#include "MeshUVChannelInfo.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuR/Operations.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CONodeSkeletalMeshRemapUVs)


#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


static_assert(MAX_TEXCOORDS == MUTABLE_MAX_UV_CHANNELS, "Update the UV source properties of UCONodeSkeletalMeshRemapUVs.");


FText UCONodeSkeletalMeshRemapUVs::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("SkeletalMeshRemapUVs_NodeTitle", "Skeletal Mesh Remap UVs");
}


FLinearColor UCONodeSkeletalMeshRemapUVs::GetNodeTitleColor() const
{
	return UEdGraphSchema_CustomizableObject::GetPinTypeColor(UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}


FText UCONodeSkeletalMeshRemapUVs::GetTooltipText() const
{
	return LOCTEXT("SkeletalMeshRemapUVs_Tooltip", "Remaps the UV channels of the input Skeletal Mesh. Every UV channel of the result is copied from the selected UV channel of the input (0 to 3), or set to zero if -1 is selected or the input does not have that channel.\n\n"
		"Tangents are not recomputed, so changing the source of UV0 can break normal maps unless the sections recompute their tangents at runtime.");
}


void UCONodeSkeletalMeshRemapUVs::AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins)
{
	SkeletalMeshPin = CustomCreatePin(EGPD_Input, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);

	OutputPin = CustomCreatePin(EGPD_Output, UEdGraphSchema_CustomizableObject::PC_SkeletalMesh);
}

#undef LOCTEXT_NAMESPACE
