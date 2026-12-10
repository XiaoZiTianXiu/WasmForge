// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tags/ScriptableToolGroupSet.h"

#include "EditableScriptableToolGroupSet.generated.h"

UCLASS(Transient, MinimalAPI)
class UEditableScriptableToolGroupSet : public UObject
{
public:
	GENERATED_BODY()

	UEditableScriptableToolGroupSet();

	void SetGroups(const FScriptableToolGroupSet::FGroupSet& InGroups);
	FScriptableToolGroupSet::FGroupSet& GetGroups();

	FString GetGroupSetExportText();

private:
	UPROPERTY()
	FScriptableToolGroupSet GroupSet;

	FProperty* GroupsProperty;
	FString GroupsPropertyAsString;
};