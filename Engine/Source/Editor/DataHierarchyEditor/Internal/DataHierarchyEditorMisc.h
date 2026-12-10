// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "UObject/NameTypes.h"
#include "DataHierarchyEditorMisc.generated.h"

class SDataHierarchyEditor;

namespace UE::DataHierarchyEditor
{
	DATAHIERARCHYEDITOR_API FName GetUniqueName(FName CandidateName, const TSet<FName>& ExistingNames);
}

UCLASS()
class UDataHierarchyEditorMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<SDataHierarchyEditor> Widget;
};