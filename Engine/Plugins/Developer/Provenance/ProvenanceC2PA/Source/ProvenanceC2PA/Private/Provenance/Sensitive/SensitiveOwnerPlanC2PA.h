// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Sensitive/SensitiveReferenceIndexC2PA.h"

namespace UE::ProvenanceC2PA
{
/** What signing does with the sensitive values of one action or ingredient. Values not named here are written as recorded. */
struct FSensitiveOwnerPlanC2PA
{
	/** Where the action's prompt is stored. Unset when it is written as recorded or dropped. */
	TOptional<FSensitiveReferenceIndexC2PA> PromptReference;

	/** Whether the action's prompt is left out of the manifest. */
	bool bDropPrompt = false;

	/** Where each sensitive custom data value is stored, keyed by the identifier it was recorded under, in the order the references are written. */
	TMap<FString, FSensitiveReferenceIndexC2PA> CustomDataReferences;

	/** Identifiers of custom data left out of the manifest. */
	TSet<FString> DroppedCustomDataIds;
};
}
