// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#define UE_API SCENESTATEMACHINEGRAPH_API

class UEdGraph;
struct FEdGraphPinType;
struct FPropertyBagPropertyDesc;

namespace UE::SceneState::Graph
{
	UE_API bool CanDirectlyRemoveGraph(UEdGraph* InGraph);

	UE_API void RemoveGraph(UEdGraph* InGraph);

	/** Gets the given property desc as a pin compatible for blueprints */
	UE_API FEdGraphPinType GetPropertyDescAsPin(const FPropertyBagPropertyDesc& InPropertyDesc);

} // UE::SceneState::Graph

#undef UE_API
