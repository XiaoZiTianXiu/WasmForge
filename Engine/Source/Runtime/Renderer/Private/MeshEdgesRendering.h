// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MeshEdges.h"

class FRDGBuilder;
class FViewInfo;
struct FCompositePrimitiveInputs;
struct FScreenPassRenderTarget;

void InitMeshEdgesViewExtension();

void ComposeMeshEdges(FRDGBuilder& GraphBuilder,
						const FViewInfo& View,
						FScreenPassRenderTarget& EditorPrimitivesColor,
						FScreenPassRenderTarget& EditorPrimitivesDepth);
