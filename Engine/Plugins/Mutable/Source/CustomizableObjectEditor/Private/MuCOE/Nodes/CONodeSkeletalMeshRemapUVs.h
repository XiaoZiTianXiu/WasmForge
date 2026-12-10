// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"

#include "CONodeSkeletalMeshRemapUVs.generated.h"

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


/**
 * Remaps the UV channels of the input Skeletal Mesh. Every UV channel of the result is copied from the selected UV channel
 * of the input (0 to 3), or set to zero (-1). Other values are reported as errors when the object is compiled. The result has as many UV channels as needed to hold the last one that receives UVs, and at
 * least one. Meshes of the input without UVs are left without them.
 */
UCLASS()
class UCONodeSkeletalMeshRemapUVs : public UCustomizableObjectNode
{
	GENERATED_BODY()

public:

	// EdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;

protected:

	// UCustomizableObjectNode interface
	virtual void AllocateDefaultPins(UCustomizableObjectNodeRemapPins* RemapPins) override;

public:

	/** UV channel of the input (0 to 3) copied to UV0 of the result, or -1 to set it to zero. */
	UPROPERTY(EditAnywhere, Category = RemapUVs, meta = (DisplayName = "UV0"))
	int32 UV0Source = 0;

	/** UV channel of the input (0 to 3) copied to UV1 of the result, or -1 to set it to zero. */
	UPROPERTY(EditAnywhere, Category = RemapUVs, meta = (DisplayName = "UV1"))
	int32 UV1Source = 1;

	/** UV channel of the input (0 to 3) copied to UV2 of the result, or -1 to set it to zero. */
	UPROPERTY(EditAnywhere, Category = RemapUVs, meta = (DisplayName = "UV2"))
	int32 UV2Source = 2;

	/** UV channel of the input (0 to 3) copied to UV3 of the result, or -1 to set it to zero. */
	UPROPERTY(EditAnywhere, Category = RemapUVs, meta = (DisplayName = "UV3"))
	int32 UV3Source = 3;

	/** Skeletal Mesh whose UV channels are remapped. */
	UPROPERTY()
	FEdGraphPinReference SkeletalMeshPin;

private:

	UPROPERTY()
	FEdGraphPinReference OutputPin;
};
