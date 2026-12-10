// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editors/ObjectTreeGraphNode.h"

#include "CameraObjectInterfaceParameterGraphNode.generated.h"

class UCameraObjectInterfaceParameterBase;

/**
 * Custom graph editor node for a camera rig parameter getter.
 */
UCLASS()
class UCameraObjectInterfaceParameterGraphNode : public UObjectTreeGraphNode
{
	GENERATED_BODY()

public:

	/** Creates a new graph node. */
	UCameraObjectInterfaceParameterGraphNode(const FObjectInitializer& ObjInit);

	/** Finds the camera interface parameter. */
	UCameraObjectInterfaceParameterBase* GetInterfaceParameter() const;

public:

	// UEdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
};

