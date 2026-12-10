// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"

class IStructViewerFilter;
class UScriptStruct;

namespace UE::UAF::Editor
{

// Whether a struct can be picked as native shared variables: native (not user-defined), BlueprintType and not Hidden.
UAFEDITOR_API bool IsPickableNativeSharedVariablesStruct(const UScriptStruct* InStruct);

// A struct viewer filter offering the pickable native shared variable structs, except InExcludedStructs.
// A UScriptStruct property gets a picker using it with meta = (CustomWidget = "UAFNativeSharedVariablesStruct").
UAFEDITOR_API TSharedRef<IStructViewerFilter> MakeNativeSharedVariablesStructFilter(TArray<FSoftObjectPath> InExcludedStructs = {});

}
