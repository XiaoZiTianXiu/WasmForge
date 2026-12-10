// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphNodeKnot.h"


// To avoid multiple inheritance SCustomizableObjectNodeReroutePin does not inherit from SCustomizableObjectNodePin but reimplements its functionalities.
class SCustomizableObjectNodeReroutePin : public SGraphPinKnot
{
public:
	SLATE_BEGIN_ARGS(SCustomizableObjectNodeReroutePin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InPin);

protected:
	// SGraphPin interface
	virtual const FSlateBrush* GetPinIcon() const override;

	const FSlateBrush* PassThroughImageConnected = nullptr;
	const FSlateBrush* PassThroughImageDisconnected = nullptr;
};

