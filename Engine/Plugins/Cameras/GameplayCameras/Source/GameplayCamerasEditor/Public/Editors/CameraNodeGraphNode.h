// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editors/ObjectTreeGraphNode.h"

#include "CameraNodeGraphNode.generated.h"

class UCameraNode;

/**
 * Custom graph node for camera nodes. They mostly differ by showing input pins for any 
 * camera parameter property.
 */
UCLASS()
class UCameraNodeGraphNode : public UObjectTreeGraphNode
{
	GENERATED_BODY()

public:

	/** Creates a new graph node. */
	UCameraNodeGraphNode(const FObjectInitializer& ObjInit);

	virtual void BeginDestroy() override;

public:

	// UEdGraphNode interface.
	virtual void AllocateDefaultPins() override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;

	// UObjectTreeGraphNode interface.
	virtual void OnInitialize() override;

private:

	void OnCustomCameraNodeParametersChanged(const UCameraNode* CameraNode);
};

