// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "RHI.h"
#include "RHICommandList.h"
#include "RenderResource.h"

#include "IPFMExporter.h"

class FPFMExporterMesh;

class FPFMExporterShader
{
public:
	static bool ApplyPFMExporter_RenderThread(
		FRHICommandListImmediate& RHICmdList, 
		const FStaticMeshLODResources& SrcMeshResource,
		const FMatrix& MeshToOrigin,
		FPFMExporterMesh& DstPfmMesh
	);
};