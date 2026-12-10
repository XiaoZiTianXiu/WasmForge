// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigShowSchematicViewportOverride.h"

#include "Framework/Application/SlateApplication.h"
#include "Settings/ControlRigSettings.h"

namespace UE::ControlRigEditor
{
	void FControlRigShowSchematicViewportOverride::OverrideDuringDragDrop(const bool bOverrideShowSchematicViewport)
	{
		const bool bDragDropping = FSlateApplication::Get().IsDragDropping();
		if (bDragDropping && !TickerHandle.IsValid())
		{
			const bool bRestoreState = UControlRigEditorSettings::Get()->bShowSchematicViewInModularRig;
			UControlRigEditorSettings::Get()->bShowSchematicViewInModularRig = bOverrideShowSchematicViewport;

			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[bRestoreState](float DeltaTime)
				{
					if (IsEngineExitRequested())
					{
						return false;
					}

					if (!FSlateApplication::Get().IsDragDropping())
					{
						UControlRigEditorSettings::Get()->bShowSchematicViewInModularRig = bRestoreState;

						return false;
					}

					return true;
				}));
		}
	}
}
