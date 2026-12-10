// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Provenance/Data/History/EngineIdentity.h"
#include "Provenance/Payload/UnrealProvenanceFormatVersionC2PA.h"
#include "Templates/SharedPointer.h"

class FJsonObject;
struct FEngineIdentitySettings;

/**
 * Builds what the com.epicgames.unreal.engine assertion says: which build recorded this manifest, and in what shape.
 *
 * Plain fields rather than the struct text the asset assertion carries, because every value here is a number or a name
 * that will never be renamed, so the reflection system's tolerance buys nothing - and a viewer that knows nothing about
 * Unreal can read a changelist out of it without parsing a version string.
 */
namespace UE::ProvenanceC2PA::EngineIdentityAssertion
{
/**
 * @return The build's values, each as its own field, with the branch left out where the project does not disclose it.
 *
 * Shared with the action that records a build being superseded, so that the two spell the same build the same way.
 * @see EngineVersionChangedAction.
 */
TSharedRef<FJsonObject> MakeEngineObject(const FEngineIdentity& InIdentity, const FEngineIdentitySettings& InEngineIdentitySettings);

/** @return What the assertion carries: the build, plus the format the Unreal data around it is written in. */
TSharedRef<FJsonObject> MakeAssertionData(
	const FEngineIdentity& InIdentity,
	EUnrealProvenanceFormatVersionC2PA InFormatVersion,
	const FEngineIdentitySettings& InEngineIdentitySettings
	);

/**
 * @return The build InData names, or unset where it names none. The inverse of MakeEngineObject.
 *
 * The branch comes back empty where the build that wrote this did not disclose one, which is not the same as it having
 * had none. Nothing in the object says which of the two happened.
 */
TOptional<FEngineIdentity> ReadEngineObject(const FJsonObject& InData);

/**
 * @return Which build recorded InManifest, or unset where it states none.
 *
 * Unset for a manifest another tool wrote, and for the store a captured content file produces, which states no
 * assertions at all.
 */
TOptional<FEngineIdentity> ReadFromManifest(const FJsonObject& InManifest);
}
