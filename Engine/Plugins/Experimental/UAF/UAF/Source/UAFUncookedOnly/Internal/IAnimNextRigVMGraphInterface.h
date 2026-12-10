// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IAnimNextRigVMGraphInterface.generated.h"

class URigVMGraph;
class URigVMEdGraph;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UUAFRigVMGraphInterface : public UInterface
{
	GENERATED_BODY()
};

// Interface for entries that contain a RigVM graph
class IUAFRigVMGraphInterface
{
	GENERATED_BODY()

public:
	// Get the AnimNext graph name
	virtual const FName& GetGraphName() const = 0;

	// Get the RigVM graph
	virtual URigVMGraph* GetRigVMGraph() const = 0;

	// Get the Editor graph
	virtual URigVMEdGraph* GetEdGraph() const = 0;

private:
	friend class UUAFRigVMAssetEditorData;

	// Set the RigVM graph
	virtual void SetRigVMGraph(URigVMGraph* InGraph) = 0;

	// Get the Editor graph
	virtual void SetEdGraph(URigVMEdGraph* InGraph) = 0;
};
