// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "CompositeEditorSettingsTypes.generated.h"

/** Material preset used when registering a plate composite mesh. */
UENUM(BlueprintType)
enum class ECompositeMeshAppliedMaterialType : uint8
{
	/** Apply the built-in lit masked material to the registered composite mesh. */
	LitMaskedMaterial,
	/** Apply the built-in unlit alpha composite material to the registered composite mesh. */
	UnlitAlphaMaterial,
	/** Apply the custom material selected in the Composite editor settings. */
	CustomMaterial
};

/** Controls the composite mesh debug overlay driven by MPC_Composite. */
UENUM(BlueprintType)
enum class ECompositeMeshVisualizationMode : uint8
{
	/** Hide the composite mesh debug grid. */
	Disabled,
	/** Show the debug grid only when the active Composite actor's camera is not being piloted. */
	EnabledWhenNotPiloting,
	/** Show the composite mesh debug grid even while piloting. */
	Enabled,
};
