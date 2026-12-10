// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"

/** MCP tool: the GeometryScript mesh operations RunMeshOps accepts, each with
 *  its parameters (dotted names, types, defaults, ranges, enum options). Drives
 *  the Unreal Canvas meshOp node's op picker and parameter fields. Tool name: ListMeshOps */
DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasListMeshOpsTool, "ListMeshOps");

/** MCP tool: runs an ordered list of mesh ops on a .glb from Unreal Canvas storage and
 *  writes the result as a .glb plus a lossless sidecar for the next op.
 *  Ops run on a worker thread. Tool name: RunMeshOps */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasRunMeshOpsTool, "RunMeshOps");

namespace UE::UnrealCanvasBridge
{
	/** Adds the mesh op tools, BakeMeshTextures among them. */
	void AddMeshOpsTools(FUnrealCanvasToolList& OutTools);
}

namespace UE::UnrealCanvasBridge::MeshOps
{
	/**
	 * Fails the RunMeshOps calls not yet on a worker (waiting for a chain, or
	 * loading their input) and any later call, and stops running chains at their
	 * next op. Passed to RegisterMeshWorkExitWait,
	 * which calls it before it waits for mesh work.
	 */
	void StopMeshOps();
}
