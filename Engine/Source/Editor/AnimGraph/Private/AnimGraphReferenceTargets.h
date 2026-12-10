// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

class UBlueprint;
class UEdGraphNode;

namespace UE::AnimGraph
{
	// An asset player is "<Graph>/<Node>", a state machine is the name of its graph, and a state is "<StateMachine>/<State>". Empty for any other node.
	FString SpellReferenceTarget(const UEdGraphNode& Node);

	// The one node of the Blueprint that spells Target, or null when none or several do.
	UEdGraphNode* FindReferenceTarget(const UBlueprint& Blueprint, const FString& Target);
}
