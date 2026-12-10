// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectPtr.h"

class UDataLinkNode;
struct FDataLinkPin;

/** Short-lived data containing a pin reference with the Node that owns it. */
struct FDataLinkPinReference
{
	explicit FDataLinkPinReference(const UDataLinkNode* InOwningNode, const FDataLinkPin* InPin)
		: OwningNode(InOwningNode)
		, Pin(InPin)
	{
	}

	TObjectPtr<const UDataLinkNode> OwningNode;

	const FDataLinkPin* Pin = nullptr;
};
