// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/Array.h"
#include "Provenance/Data/History/ManifestHistory.h"
#include "Provenance/Sensitive/Publishing/PublishedActionC2PA.h"
#include "Provenance/Sensitive/Publishing/PublishedIngredientC2PA.h"

namespace UE::ProvenanceC2PA { struct FSensitiveDataPlanC2PA; }

/** Applies a sensitive data plan to a History, so that building a manifest only ever sees what it may state. */
namespace UE::ProvenanceC2PA::SensitivePublishing
{
/** @return One entry per action of InHistory, in the same order, as InPlan says the manifest states it. */
TArray<FPublishedActionC2PA> PublishActions(const FManifestHistory& InHistory, const FSensitiveDataPlanC2PA& InPlan);

/** @return One entry per ingredient of InHistory, in the same order, as InPlan says the manifest states it. */
TArray<FPublishedIngredientC2PA> PublishIngredients(const FManifestHistory& InHistory, const FSensitiveDataPlanC2PA& InPlan);
}

#endif // WITH_C2PA
