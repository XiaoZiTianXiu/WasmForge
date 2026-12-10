// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/StringFwd.h"
#include "Provenance/Data/Generic/EProvenanceActionType.h"

/**
 * The names of the actions Unreal records, and what they mean.
 *
 * The names live here rather than at the site that writes each one because reading is a second site that has to spell
 * every one of them, and two spellings of a string that ends up in a signature is how the two drift apart.
 */
namespace UE::ProvenanceC2PA::ActionTypeUtils
{
/**
 * @return What InActionName means, or Unknown for a predefined action this build does not model and for any action
 * another entity invented.
 *
 * Only this direction: nothing needs to turn the type back into a name, because each function that records an action
 * already knows which one it is recording.
 */
AssetProvenance::EProvenanceActionType FromActionName(FStringView InActionName);
}

#endif // WITH_C2PA
