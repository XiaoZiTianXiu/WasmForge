// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SRigVMGraphNode.h"

class UAnimNextEdGraphNode;

class SAnimNextGraphNode : public SRigVMGraphNode
{
public:
	SLATE_BEGIN_ARGS(SAnimNextGraphNode)
		: _GraphNodeObj(nullptr)
		{}

	SLATE_ARGUMENT(UAnimNextEdGraphNode*, GraphNodeObj)

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	// SGraphNode interface
	virtual TSharedRef<SWidget> CreateIconWidget() override;
};
