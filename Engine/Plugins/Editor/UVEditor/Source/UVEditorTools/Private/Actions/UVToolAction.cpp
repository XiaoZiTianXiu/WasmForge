// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Actions/UVToolAction.h"

#include "ContextObjectStore.h"
#include "Selection/UVToolSelectionAPI.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UVToolAction)

#define LOCTEXT_NAMESPACE "UUVToolAction"

using namespace UE::Geometry;

void UUVToolAction::Setup(UInteractiveToolManager* ToolManagerIn)
{
	ToolManager = ToolManagerIn;

	UContextObjectStore* ContextStore = GetToolManager()->GetContextObjectStore();
	SelectionAPI = ContextStore->FindContext<UUVToolSelectionAPI>();
	checkSlow(SelectionAPI);
	EmitChangeAPI = ContextStore->FindContext<UUVToolEmitChangeAPI>();
}

void UUVToolAction::Shutdown()
{
	SelectionAPI = nullptr;
	EmitChangeAPI = nullptr;
}

#undef LOCTEXT_NAMESPACE
