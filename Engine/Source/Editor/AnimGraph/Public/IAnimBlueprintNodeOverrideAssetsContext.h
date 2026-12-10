// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Class.h"

struct FAnimNode_Base;

// Interface passed to per-node OverrideAssets override point
class IAnimBlueprintNodeOverrideAssetsContext
{
public:
	virtual ~IAnimBlueprintNodeOverrideAssetsContext() = default;

	// Get the anim node to override
	template<typename AnimNodeType>
	AnimNodeType& GetAnimNode() const
	{
		check(GetAnimNodeTypeImpl()->IsChildOf(AnimNodeType::StaticStruct()));
		return static_cast<AnimNodeType&>(*GetAnimNodeImpl());
	}
	
	// Get all of the assets to override with
	TArrayView<UObject* const> GetAssets() const { return GetAssetsImpl(); }

protected:
	// Get the anim node to override
	virtual FAnimNode_Base* GetAnimNodeImpl() const = 0;

	// Get the type of the anim node to override
	virtual UScriptStruct* GetAnimNodeTypeImpl() const = 0;
	
	// Get all of the assets to override with
	virtual TArrayView<UObject* const> GetAssetsImpl() const = 0;
};