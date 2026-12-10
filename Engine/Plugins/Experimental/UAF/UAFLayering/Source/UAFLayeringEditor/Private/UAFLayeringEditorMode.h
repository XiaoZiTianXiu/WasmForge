// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Tools/UEdMode.h"
#include "UAFLayeringEditorMode.generated.h"

UCLASS()
class UUAFLayeringEditorMode : public UEdMode
{
	GENERATED_BODY()
public:
	const static FEditorModeID EM_UAFLayeringMode;
	
	UUAFLayeringEditorMode();
	virtual void Exit() override;
	virtual void CreateToolkit() override;
};
