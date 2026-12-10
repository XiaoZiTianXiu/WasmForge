// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GizmoSettings.h"
#include "EditorInteractiveGizmoManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GizmoSettings)

void UGizmoSettings::PostInitProperties()
{
	Super::PostInitProperties();

	bool bConfigNeedsUpdate = false;

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (bEnableNewGizmos_DEPRECATED)
	{
		UEditorInteractiveGizmoManager::SetUsesNewTRSGizmos(bEnableNewGizmos_DEPRECATED);
		bEnableNewGizmos_DEPRECATED = false;

		bConfigNeedsUpdate = true;
	}

	FGizmosParameters DefaultGizmosParameters;
	if (GizmoParameters_DEPRECATED.bAdditiveIndirectAxes != DefaultGizmosParameters.bAdditiveIndirectAxes ||
		GizmoParameters_DEPRECATED.bEnableExplicit != DefaultGizmosParameters.bEnableExplicit ||
		GizmoParameters_DEPRECATED.RotateMode != DefaultGizmosParameters.RotateMode)
	{
		UEditorInteractiveGizmoManager::SetGizmosParameters(GizmoParameters_DEPRECATED);

		bConfigNeedsUpdate = true;
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	if (bConfigNeedsUpdate)
	{
		SaveConfig();
	}
}
