// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/PlatformMisc.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MetaHuman
{
struct FMetaHumanImportDescription;

namespace TestUtils
{
	/**
	 * Add the necessary latent commands to validate a MetaHuman of the given name
	 * @param InImportDescription an import description describing the MetaHuman to be validate
	 */
	METAHUMANSDKEDITOR_API void AddValidateMetaHumanLatentCommands(const FMetaHumanImportDescription& InImportDescription);
}
}

#endif // WITH_DEV_AUTOMATION_TESTS
