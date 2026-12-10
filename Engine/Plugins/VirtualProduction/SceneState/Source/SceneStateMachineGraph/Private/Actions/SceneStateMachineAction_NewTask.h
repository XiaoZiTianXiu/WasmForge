// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphSchema.h"

namespace UE::SceneState::Graph
{

/** Adds a new task node to the State Machine Graph */
struct FStateMachineAction_NewTask : public FEdGraphSchemaAction
{
	FStateMachineAction_NewTask() = default;

	explicit FStateMachineAction_NewTask(const UScriptStruct* InTaskStruct, int32 InSectionId);

	//~ Begin FEdGraphSchemaAction
	virtual UEdGraphNode* PerformAction(UEdGraph* InParentGraph, UEdGraphPin* InSourcePin, const FVector2f& InLocation, bool bInSelectNewNode = true) override;
	virtual void AddReferencedObjects(FReferenceCollector& InCollector) override;
	//~ End FEdGraphSchemaAction

private:
	TObjectPtr<const UScriptStruct> TaskStruct;
};

} // UE::SceneState::Graph
