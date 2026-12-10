// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "StructUtils/InstancedStruct.h"

/**
 * Custom data between the struct a caller handed over and the text everything else carries.
 *
 * The text is produced when the data is recorded, not when it is signed, and it is the text that is stored with the
 * asset. So the caller's struct is resolved once, while the caller is still there to have it, and nothing afterwards -
 * building a manifest, signing it, writing it out - has to resolve anything.
 *
 * The caller's struct goes in as it is, with nothing wrapped around it. Its text form names its own type - the struct's
 * path name followed by its properties - so a reader resolves it without being told what to expect, and without this
 * module keeping a registry of every struct a caller might attach. Renames on both the struct and its properties follow
 * [CoreRedirects] like any other exported text. Which engine build wrote it is stated once per manifest, by the
 * com.epicgames.unreal.engine assertion, rather than on every entry.
 */
namespace UE::ProvenanceC2PA::ActionCustomData
{
/** @return InData exported, ready to be stored and later written into a manifest as it stands. */
FString ToPayloadText(const FInstancedStruct& InData);

/**
 * @return The struct InText carries, or unset where this build cannot make sense of it, having said why.
 *
 * Unset is ordinary rather than a fault: text recorded by a plugin this build does not have names a struct nothing
 * here can resolve. Callers skip such an entry and keep the rest.
 *
 * @param InIdentifier What the entry is called, for the message where there is one to log.
 */
TOptional<FInstancedStruct> FromPayloadText(const FString& InText, const FString& InIdentifier);

/**
 * @return Every entry of InCustomData exported, keyed as it was, without any entry holding no struct.
 *
 * An action carrying an empty struct is refused before this, so the entries dropped here are an ingredient's, whose
 * custom data a caller fills in without anything between. @see ToPayloadText.
 */
TMap<FString, FString> ToPayloadTexts(const TMap<FString, FInstancedStruct>& InCustomData);

/**
 * @return The structs InCustomData carries, keyed as they were, without the entries this build cannot resolve.
 *
 * Entries are dropped rather than handed back empty, so that whoever reads this never has to ask whether what it was
 * given is really there. @see FromPayloadText for which entries go and why.
 */
TMap<FString, FInstancedStruct> FromPayloadTexts(const TMap<FString, FString>& InCustomData);
}
