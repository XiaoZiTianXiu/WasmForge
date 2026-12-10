// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtrTemplates.h"

class SWidget;
class UInteractiveToolsContext;

namespace UE::ModelessTools
{
	/**
	 * Build the Accept / Cancel / Complete button cluster bound to a tools-context.
	 *
	 * Visibility / enabled state of each button is driven by the context's
	 * predicates (CanAcceptActiveTool / ActiveToolHasAccept / CanCompleteActiveTool).
	 * Clicking dispatches Context->EndTool(EToolSide::Mouse, ...).
	 *
	 * Used by the bottom quick-settings strip and (when the sectioned details
	 * view is active with no quick-settings rows) by the sectioned panel.
	 */
	MODELESSTOOLS_API TSharedRef<SWidget> MakeToolCompletionButtons(TWeakObjectPtr<UInteractiveToolsContext> WeakContext);
}
