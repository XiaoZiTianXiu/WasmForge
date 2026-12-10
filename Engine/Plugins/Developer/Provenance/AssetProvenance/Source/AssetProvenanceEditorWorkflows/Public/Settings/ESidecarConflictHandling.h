// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "ESidecarConflictHandling.generated.h"

/** What exporting does when the sidecar file it would write already exists. */
UENUM()
enum class EAssetProvenanceEditorWorkflows_SidecarConflictHandling : uint8
{
	Ask,
	Overwrite,
	Skip,

	Count UMETA(Hidden)
};

namespace UE::AssetProvenanceEditorWorkflows
{
using ESidecarConflictHandling = EAssetProvenanceEditorWorkflows_SidecarConflictHandling;
}
