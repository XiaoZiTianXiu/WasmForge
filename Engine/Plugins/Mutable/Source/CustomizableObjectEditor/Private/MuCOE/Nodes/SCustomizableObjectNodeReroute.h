// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphNodeKnot.h"
#include "Templates/SharedPointer.h"

class SGraphPin;
class UEdGraphPin;


// To avoid multiple inheritance SCustomizableObjectNodeReroute does not inherit from SCustomizableObjectNode but reimplements its functionalities.
class SCustomizableObjectNodeReroute : public SGraphNodeKnot
{
public:
	SLATE_BEGIN_ARGS(SGraphNodeKnot) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphNode* InKnot);
	
	// SGraphNode interface
	virtual TSharedPtr<SGraphPin> CreatePinWidget(UEdGraphPin* Pin) const override;
};

