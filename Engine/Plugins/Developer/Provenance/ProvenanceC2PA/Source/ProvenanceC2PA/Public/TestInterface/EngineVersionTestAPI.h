// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Build.h"

#if WITH_AUTOMATION_WORKER

#include "Misc/EngineVersion.h"
#include "Misc/Optional.h"

/**
 * Interface for the purpose of testing.
 */
namespace UE::ProvenanceC2PA::TestInterface
{
/**
 * Which build this plugin believes it is running as, or unset to use the real one.
 *
 * @see FScopedEngineVersionOverride in ProvenanceTest, which is what a test should use. Setting the variable by hand
 * leaves it set for every test that runs afterwards.
 */
extern PROVENANCEC2PA_API TOptional<FEngineVersion> OverrideTestEngineVersion;
}

#endif // WITH_AUTOMATION_WORKER
