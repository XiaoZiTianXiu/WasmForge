// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Math/MathFwd.h"
#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"
#include "Misc/Optional.h"

class FJsonObject;

/**
 * MCP tool: the camera of the perspective level viewport (the active one when it is a perspective view or pilots a
 * camera, else the first perspective one): transform, intrinsics, the editor world's package path, the Preview
 * Platform and what it pilots.
 * Tool name: GetViewportCamera
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasGetViewportCameraTool, "GetViewportCamera");

/**
 * MCP tool: moves the perspective level viewport's camera, or the actor it pilots as one undo step, and returns the
 * camera read back with what moved, whether Undo puts it back and a note saying so.
 * Tool name: SetViewportCamera
 */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetViewportCameraTool, "SetViewportCamera");

namespace UE::UnrealCanvasBridge
{
	void AddViewportCameraTools(FUnrealCanvasToolList& OutTools);
}

namespace UE::UnrealCanvasBridge::ViewportCamera
{
	/** Where a SetViewportCamera call asks the camera to go. An axis left unset keeps the camera's own. */
	struct FCameraRequest
	{
		TOptional<double> X;
		TOptional<double> Y;
		TOptional<double> Z;
		TOptional<double> Pitch;
		TOptional<double> Yaw;
		TOptional<double> Roll;

		/** Horizontal, in degrees; set only when the request names one above 0. */
		TOptional<double> FieldOfView;

		/** Whether the request names any location or rotation axis. */
		bool HasPose() const;
	};

	/** The lens a field of view goes to. */
	enum class ELens : uint8
	{
		/** The level viewport's own: ULevelEditorSubsystem::SetLevelViewportFOV's range. */
		Viewport,
		/** A piloted actor's camera, which the viewport looks through under Exact Camera View. */
		Camera,
	};

	/**
	 * Reads a SetViewportCamera call's arguments: transform.location {x, y, z} in cm, transform.rotation
	 * {pitch, yaw, roll} in degrees and intrinsics.fov_h in degrees. Returns false, with the reason, when a part is
	 * there but malformed. A fov_h of 0 or less names no field of view, as a Camera pin without one carries.
	 */
	bool ParseCameraRequest(const FJsonObject& Params, FCameraRequest& OutRequest, FString& OutError);

	/** InOutLocation and InOutRotation with the axes Request names replaced. */
	void ApplyCameraRequest(const FCameraRequest& Request, FVector& InOutLocation, FRotator& InOutRotation);

	/** Why Lens can't take FieldOfView (horizontal degrees), or empty when it can. */
	FString FieldOfViewRefusal(double FieldOfView, ELens Lens);
}
