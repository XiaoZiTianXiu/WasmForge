// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphPin.h"

namespace UE::UAF::Editor
{

class SGraphPinModuleEvent : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SGraphPinModuleEvent) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

private:
	virtual TSharedRef<SWidget>	GetDefaultValueWidget() override;
};

}