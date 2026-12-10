// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraphUtilities.h"
#include "Templates/SharedPointer.h"

class UEdGraphNode;

#define UE_API SCRIBBLEEDITOR_API

class FScribbleEdGraphPanelNodeFactory : public FGraphPanelNodeFactory
{
	UE_API virtual TSharedPtr<class SGraphNode> CreateNode(UEdGraphNode* Node) const override;
};

#undef UE_API
