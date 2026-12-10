// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/Guid.h"
#include "Provenance/Data/Sensitive/SensitiveDataHandle.h"

namespace UE::AssetProvenance
{
/** What IDataProvenance::CollectSensitiveInfo found. Pass it unchanged to the signing call that follows. */
struct FSensitiveDataCollection
{
	/** One per value handed to the collector. */
	TArray<FSensitiveDataHandle> Handles;

	/** The working manifest's version when it was collected. Signing fails if the working manifest changed since. */
	FGuid HistoryVersion;
};
}
