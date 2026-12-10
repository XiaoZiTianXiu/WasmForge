// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "VisualizerInterfaces.h"

#include "VisualizerColumns.generated.h"

/** Column containing an ITF Visualizer. */
USTRUCT(meta = (DisplayName = "ITF Visualizer"))
struct FITFVisualizerColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	TSharedPtr<UE::InteractiveVisualizers::IVisualizer> Visualizer = nullptr;
};
