// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/NameTypes.h"

class FJsonObject;

/**
 * The tags and reflected structs Unreal attaches to whatever it records, and how they get into a manifest.
 *
 * Shared between actions and ingredients because the two differ only in which object the keys hang off and what that
 * object is called - an action's `parameters`, an ingredient's `metadata` - while what a caller may attach, how it is
 * stamped and how it reads back are the same in both. Two copies of this would be two chances for a tag written one way
 * to be read back another.
 *
 * Both places are also the only place on their owner where a key the library does not recognise survives to a signature.
 * Anything written beside them, at the owner's top level, is dropped in silence with the call still reporting success.
 */
namespace UE::ProvenanceC2PA::UnrealCustomData
{
/** Adds InTags to InOutTarget, or leaves it untouched when there are none. */
void WriteTags(FJsonObject& InOutTarget, TConstArrayView<FName> InTags);

/**
 * Adds one key per entry to InOutTarget, each holding the text the entry was recorded as.
 *
 * Nothing is converted here: the text was produced when the data was recorded. @see ActionCustomData::ToPayloadText.
 *
 * @return Whether every identifier could be written. Only a malformed identifier fails, which recording refuses
 * already, and the reason is logged either way.
 */
bool WriteCustomData(FJsonObject& InOutTarget, const TMap<FString, FString>& InCustomData);

/**
 * Lists the labels of the external references holding the owner's sensitive values, or leaves InOutTarget untouched when
 * there are none. @see Keys::Unreal::CustomData::SensitiveDataLinkKey
 */
void WriteSensitiveDataLink(FJsonObject& InOutTarget, TConstArrayView<FString> InReferenceLabels);

/** Reads back what WriteTags wrote, ignoring anything that is not a string. */
void ReadTags(const FJsonObject& InSource, TArray<FName>& OutTags);

/**
 * Reads back what WriteCustomData wrote.
 *
 * Keys this does not recognise are ignored, which is what keeps the standard's own and those belonging to a particular
 * Unreal action out of a caller's custom data. One unreadable entry is skipped rather than failing the read, because the
 * rest of what surrounds it is still worth having.
 */
void ReadCustomData(const FJsonObject& InSource, TMap<FString, FInstancedStruct>& OutCustomData);

/** @return The labels WriteSensitiveDataLink wrote, skipping anything that is not a string. Empty when there is no link. */
TArray<FString> ReadSensitiveDataLink(const FJsonObject& InSource);
}

#endif // WITH_C2PA
