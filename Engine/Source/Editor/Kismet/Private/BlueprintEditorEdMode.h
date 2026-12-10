// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Tools/DefaultEdMode.h"
#include "BlueprintEditorEdMode.generated.h"

UCLASS()
class UBlueprintEditorEdMode : public UAssetEdModeDefault
{
	GENERATED_BODY()
	
public:
	static inline const FEditorModeID Id = TEXT("BlueprintEditorEdMode");
	
	UBlueprintEditorEdMode();
	
	virtual bool ShouldDrawWidget() const override;
	virtual EEditAction::Type GetActionDragDuplicate() override;
};
