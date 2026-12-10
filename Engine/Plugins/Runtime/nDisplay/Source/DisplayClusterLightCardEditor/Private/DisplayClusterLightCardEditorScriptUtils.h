// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterLightCardEditorScriptTypes.h"
#include "DisplayClusterMeshProjectionRenderer.h"
#include "Editor/UnrealEdTypes.h"
#include "Engine/EngineBaseTypes.h"

/** Helpers shared by the UDisplayClusterLightCardEditorSubsystem implementation files. */
namespace UE::DisplayClusterLightCardEditor::Script
{
	/** A Light Card Editor view projection and its default ("reset view") camera. */
	struct FProjectionViewSettings
	{
		EDisplayClusterMeshProjectionType ProjectionType = EDisplayClusterMeshProjectionType::Linear;

		/** LVT_Perspective, or LVT_OrthoFreelook for the orthographic and UV views (as the Light Card Editor toolbar sets it). */
		ELevelViewportType ViewportType = LVT_Perspective;

		/** Camera rotation relative to the stage (root actor). The camera sits at the stage's view origin, except in UV. */
		FRotator ViewRotation = FRotator::ZeroRotator;

		/** Field of view in degrees; for orthographic views it sets the view size as in FDisplayClusterLightCardEditorHelper::GetSceneViewInitOptions. */
		float FOV = 90.f;

		bool IsOrthographic() const
		{
			return ViewportType != LVT_Perspective;
		}
	};

	/** The projection settings and default camera the Light Card Editor uses for Projection. */
	FProjectionViewSettings GetProjectionViewSettings(EDisplayClusterLightCardEditorProjection Projection);

	/**
	 * The script projection for a Light Card Editor projection mode and viewport type. An orthographic Linear view maps to
	 * the orthographic face that ViewRotation (relative to the stage) looks at; the default is the editor's default
	 * orthographic camera, which looks at the top.
	 */
	EDisplayClusterLightCardEditorProjection GetScriptProjection(EDisplayClusterMeshProjectionType ProjectionType, ELevelViewportType ViewportType,
		const FRotator& ViewRotation = FVector::UpVector.Rotation());
}
