// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"

/** What every action Unreal records has in common, whichever action it is. */
namespace UE::ProvenanceC2PA::ActionUtils
{
/**
 * Hands InActionJson to InBuilder, which appends it to the manifest's actions assertion.
 *
 * Appending is all the library offers: an action cannot afterwards be edited or removed, so anything recorded twice is
 * recorded twice. Unlike the definition calls this one mutates in place and leaves the builder valid.
 *
 * @param InWhatFailed Names what could not be recorded, for the log on failure - e.g. "that the asset was edited".
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddAction(C2paFFI::FC2paBuilder& InBuilder, const FString& InActionJson, FStringView InWhatFailed);
}

#endif // WITH_C2PA
