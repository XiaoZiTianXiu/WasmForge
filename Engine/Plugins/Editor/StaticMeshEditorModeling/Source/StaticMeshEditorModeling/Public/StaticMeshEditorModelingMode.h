// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tools/LegacyEdModeWidgetHelpers.h"
#include "Tools/Modes.h"
#include "StaticMeshEditorModelingMode.generated.h"

class SBorder;

UCLASS()
class UStaticMeshEditorModelingMode : public UBaseLegacyWidgetEdMode
{
	GENERATED_BODY()

public:

	const static FEditorModeID Id;

protected:

	UStaticMeshEditorModelingMode();

	virtual void Enter() override;
	virtual bool OnRequestClose() override;

	virtual bool UsesToolkits() const override;
	virtual void CreateToolkit() override;
	
	virtual bool RequiresLegacyViewportInteractions() const override { return false; }
};
