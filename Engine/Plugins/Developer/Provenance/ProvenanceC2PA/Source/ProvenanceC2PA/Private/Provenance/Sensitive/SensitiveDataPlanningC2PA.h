// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Data/Sensitive/SensitiveDataPolicy.h"
#include "Provenance/Sensitive/ESensitiveDataPlanErrorC2PA.h"
#include "Provenance/Sensitive/SensitiveDataPlanC2PA.h"
#include "Provenance/Settings/SensitiveDataSettings.h"
#include "Templates/ValueOrError.h"

namespace UE::ProvenanceC2PA::SensitiveDataPlanning
{
/**
 * @return What the manifest signed from InHistory says in place of its sensitive values, or why it cannot be signed. Logs
 * the reason for every error. Does no network work.
 *
 * A value is sensitive if it was marked when recording, if the settings make it sensitive, or if InPolicy's sign args
 * collected it.
 */
TValueOrError<FSensitiveDataPlanC2PA, ESensitiveDataPlanErrorC2PA> MakePlan(
	const FManifestHistory& InHistory,
	const AssetProvenance::FSensitiveDataSettings& InSettings,
	const AssetProvenance::FSensitiveDataPolicy& InPolicy
	);
}
