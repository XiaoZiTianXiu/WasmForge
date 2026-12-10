// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeSkeletalMeshMerge.generated.h"


UCLASS()
class UCONodeSkeletalMeshMerge : public UCustomizableObjectNode
{
public:
	
	GENERATED_BODY()
	
	// UEdGraphNode
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	
protected:
	
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;
	
public:
	
	UPROPERTY()
	FEdGraphPinReference BaseSkeletalMeshPin;
	
	UPROPERTY()
	FEdGraphPinReference ToAddSkeletalMeshPin;
	
	UPROPERTY()
	FEdGraphPinReference SkeletalMeshOutputPin;

	/** The merged mesh keeps the Overlay Material of the Base mesh. When enabled, the sections of the Added mesh without an
	  * Overlay Material of their own keep rendering the one of the Added mesh, which is written into their material slots.
	  * Disable to leave those slots empty instead, so they render the Overlay Material of the Base mesh.
	  * Note: an Overlay Material written into a material slot takes precedence over the Overlay Material of the mesh and of
	  * the component. With this enabled, those sections of the Added mesh ignore the Overlay Material pin of the Component
	  * node and any Overlay Material set on the component at runtime. */
	UPROPERTY(EditAnywhere, Category = Merge, meta = (DisplayName = "Preserve Overlays"))
	bool bPreserveOverlays = true;
	
};
