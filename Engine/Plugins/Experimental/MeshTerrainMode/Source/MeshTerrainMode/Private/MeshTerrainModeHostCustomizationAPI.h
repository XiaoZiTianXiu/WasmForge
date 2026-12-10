// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h" // TWeakPtr, TSharedRef
#include "ToolHostCustomizationAPI.h"
#include "UObject/Object.h"

#include "MeshTerrainModeHostCustomizationAPI.generated.h"

class UInteractiveToolsContext;

namespace UE::MeshTerrain
{
class FMeshTerrainModeToolkit;

/**
 * An implementation of IToolHostCustomizationAPI meant to be used with modeling tools editor mode.
 * Mostly it just forwards the relevant requests to the mode toolkit, which changes its accept/cancel/complete
 * overlay buttons temporarily (until the next click of those buttons).
 */
UCLASS(Transient, MinimalAPI)
class UMeshTerrainModeHostCustomizationAPI : public UObject, public IToolHostCustomizationAPI
{
	GENERATED_BODY()

public:
	virtual bool SupportsAcceptCancelButtonOverride() override { return true; }
	virtual bool RequestAcceptCancelButtonOverride(FAcceptCancelButtonOverrideParams& Params) override;

	virtual bool SupportsCompleteButtonOverride() override { return true; }
	virtual bool RequestCompleteButtonOverride(FCompleteButtonOverrideParams& Params) override;

	virtual void ClearButtonOverrides() override;

	/** Helper to create, initialize, and register a UModelingToolsHostCustomizationAPI object with the context store */
	static UMeshTerrainModeHostCustomizationAPI* Register(UInteractiveToolsContext* ToolsContext, 
		TSharedRef<FMeshTerrainModeToolkit> Toolkit);

	/** Helper to deregister the UModelingToolsHostCustomizationAPI from the context store */
	static bool Deregister(UInteractiveToolsContext* ToolsContext);

protected:
	TWeakPtr<FMeshTerrainModeToolkit> Toolkit;
};
}