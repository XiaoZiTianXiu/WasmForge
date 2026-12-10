// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyAccessNodeFactory.h"
#include "SPropertyAccessNode.h"
#include "K2Node_PropertyAccess.h"

TSharedPtr<SGraphNode> FPropertyAccessNodeFactory::CreateNode(UEdGraphNode* InNode) const
{
	if(UK2Node_PropertyAccess* K2Node_PropertyAccess = Cast<UK2Node_PropertyAccess>(InNode))
	{
		return SNew(SPropertyAccessNode, K2Node_PropertyAccess);
	}

	return nullptr;
}