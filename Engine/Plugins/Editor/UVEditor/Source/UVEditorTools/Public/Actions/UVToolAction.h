// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UVToolAction.generated.h"

#define UE_API UVEDITORTOOLS_API

class UUVToolEmitChangeAPI;
class UUVToolSelectionAPI;
class UInteractiveToolManager;

UCLASS(MinimalAPI)
class UUVToolAction : public UObject
{
	GENERATED_BODY()
public:

	UE_API virtual void Setup(UInteractiveToolManager* ToolManager);
	UE_API virtual void Shutdown();
	virtual bool CanExecuteAction() const { return false;}
	virtual bool ExecuteAction() { return false; }

protected:
	UPROPERTY()
	TObjectPtr<UUVToolSelectionAPI> SelectionAPI = nullptr;

	UPROPERTY()
	TObjectPtr<UUVToolEmitChangeAPI> EmitChangeAPI = nullptr;

	TWeakObjectPtr<UInteractiveToolManager> ToolManager;

	virtual UInteractiveToolManager* GetToolManager() const { return ToolManager.Get(); }
};

#undef UE_API
