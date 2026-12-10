// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorGizmos/GizmoElementRotate.h"

#include "TransformGizmoEditorSettings.h"

FGizmoElementRotateAxisStyle::FGizmoElementRotateAxisStyle()
{
	PixelHitDistanceThreshold = 10.0f;
}

FGizmoElementRotateArcballStyle::FGizmoElementRotateArcballStyle()
{
	Colors.Default = FLinearColor(0.9f, 0.9f, 0.9f, 0.1f);
	LineColors.Default = (Colors.Default.GetValue() * 0.25f).CopyWithNewOpacity(1.0f);
	PixelHitDistanceThreshold = 15.0f;
}

EAxisRotateMode::Type FGizmoElementRotateInteraction::GetRotateMode() const
{
	if (RotateMode.IsSet())
	{
		return RotateMode.GetValue();
	}

	if (const UTransformGizmoEditorSettings* Settings = GetDefault<UTransformGizmoEditorSettings>())
	{
		return Settings->GizmosParameters.RotateMode;
	}

	return GetDefaultRotateMode();
}
