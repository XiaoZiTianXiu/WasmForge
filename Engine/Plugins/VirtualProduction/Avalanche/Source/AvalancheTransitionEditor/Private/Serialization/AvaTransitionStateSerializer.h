// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"

class FString;
class UAvaTransitionTreeEditorData;
class UStateTreeState;

class FAvaTransitionStateSerializer
{
public:
	static FString ExportText(UAvaTransitionTreeEditorData& InEditorData, TConstArrayView<UStateTreeState*> InStates);

	static bool ImportText(const FString& InText, UAvaTransitionTreeEditorData& InEditorData, UStateTreeState* InState, TArray<UStateTreeState*>& OutNewStates, UObject*& OutParent);
};
