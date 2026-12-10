// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "K2Node.h"

namespace UE::SceneState::Graph
{

struct FTransitionOptionalPinManager : FOptionalPinManager
{
	//~ Begin FOptionalPinManager
	virtual void PostInitNewPin(UEdGraphPin* InPin
		, FOptionalPinFromProperty& InRecord
		, int32 InArrayIndex
		, FProperty* InProperty
		, uint8* InPropertyAddress
		, uint8* InDefaultPropertyAddress) const override;
	//~ End FOptionalPinManager
};

} // UE::SceneState::Graph
