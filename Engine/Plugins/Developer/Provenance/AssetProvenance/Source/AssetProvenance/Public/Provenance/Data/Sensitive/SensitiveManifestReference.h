// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sensitivity/Data/Salt.h"
#include "Sensitivity/Data/SensitiveURL.h"

namespace UE::AssetProvenance
{
/** What the manifest records for one sensitive value: where it is stored, and the salt its recorded hash was made with. */
struct FSensitiveManifestReference
{
	/** Written into the manifest's external reference. */
	Sensitivity::FSensitiveURL Url;

	/** Not written into the manifest; only the hash it went into is. */
	Sensitivity::FSalt Salt;
};
}
