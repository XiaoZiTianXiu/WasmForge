// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "IPFMExporter.h"

class FPFMExporterModule 
	: public IPFMExporter
{
public:
	//////////////////////////////////////////////////////////////////////////////////////////////
	// IModuleInterface
	//////////////////////////////////////////////////////////////////////////////////////////////
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

public:
	//////////////////////////////////////////////////////////////////////////////////////////////
	// PFMExporter
	//////////////////////////////////////////////////////////////////////////////////////////////
	virtual bool ExportPFM(
		const FStaticMeshLODResources* SrcMeshResource,
		const FMatrix& MeshToOrigin,
		int PFMWidth,
		int PFMHeight,
		const FString& LocalFileName
	) override;
};
