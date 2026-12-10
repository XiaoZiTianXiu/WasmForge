// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasSpatialAnnotationMCPTool.h"

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasPlaceAnnotationTool, "Place3DAnnotation");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasListAnnotationsTool, "List3DAnnotations");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasUpdateAnnotationTool, "Update3DAnnotation");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasRemoveAnnotationTool, "Remove3DAnnotation");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasRemoveSelectedAnnotationsTool, "Remove3DAnnotationsFromSelection");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasGatherVisibleAnnotationsTool, "GatherVisibleAnnotations");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasIsolateAnnotationGroupTool, "IsolateAnnotationGroup");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasShowAllAnnotationGroupsTool, "ShowAllAnnotationGroups");

DECLARE_UNREALCANVAS_MCP_TOOL(FUnrealCanvasSetVisibleAnnotationGroupsTool, "SetVisibleAnnotationGroups");

