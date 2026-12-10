// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphPin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "MuR/Operations.h"

#include "CONodeSkeletalMeshClampLODs.generated.h"

namespace ENodeTitleType { enum Type : int; }

class UCustomizableObjectNodeRemapPins;


/**
 * Restricts the range of LODs of the input Skeletal Mesh to the ones between the min and the max LOD,
 * both included. The discarded LODs are never generated, since the clamp is applied to the LOD range
 * requested to the operations below this one.
 */
UCLASS()
class UCONodeSkeletalMeshClampLODs : public UCustomizableObjectNode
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

	/** First LOD index of the resulting range. It is included in it. */
	// The metadata bounds have to be literals, since UHT does not expand macros. A static_assert in the
	// cpp keeps them in sync with MUTABLE_MAX_LOD_INDEX.
	UPROPERTY(EditAnywhere, Category = ClampLODs, meta = (ClampMin = 0, ClampMax = 14, UIMin = 0, UIMax = 14))
	int32 MinLOD = 0;

	/** Last LOD index of the resulting range. It is included in it. */
	UPROPERTY(EditAnywhere, Category = ClampLODs, meta = (ClampMin = 0, ClampMax = 14, UIMin = 0, UIMax = 14))
	int32 MaxLOD = MUTABLE_MAX_LOD_INDEX;

	/** Skeletal Mesh whose LOD range is clamped. */
	UPROPERTY()
	FEdGraphPinReference SkeletalMeshPin;

private:

	UPROPERTY()
	FEdGraphPinReference OutputPin;
};
