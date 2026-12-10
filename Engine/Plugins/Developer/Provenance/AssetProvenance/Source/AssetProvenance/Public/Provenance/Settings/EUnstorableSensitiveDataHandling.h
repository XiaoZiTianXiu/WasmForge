// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"

#include "EUnstorableSensitiveDataHandling.generated.h"

/**
 * What the asset-level signing calls do when the asset holds sensitive data but no storage service is configured or
 * registered.
 */
UENUM()
enum class EAssetProvenance_UnstorableSensitiveDataHandling : uint8
{
	/** Sign without the sensitive data. Signing into the asset rolls forward, so the data is then lost for good. */
	Drop,

	/** Like Drop, and shows a notification that links to these settings. */
	DropWithNotification,

	/** Fail the signature and log why. */
	FailAndLog,

	/** Fail the signature, log why, and show a notification that links to these settings. */
	FailWithNotification,

	Count UMETA(Hidden)
};

namespace UE::AssetProvenance
{
using EUnstorableSensitiveDataHandling = EAssetProvenance_UnstorableSensitiveDataHandling;
}
