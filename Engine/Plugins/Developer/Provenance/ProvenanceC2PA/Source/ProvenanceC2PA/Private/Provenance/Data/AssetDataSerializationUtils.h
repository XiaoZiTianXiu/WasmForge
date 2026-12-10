// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class FArchive;
struct FAssetDataC2PA;

namespace UE::ProvenanceC2PA::AssetDataSerializationUtils
{
/**
 * Writes InAssetData's reflected properties into OutArchive, behind an envelope that makes them readable again.
 *
 * Properties are written tagged with their names, so adding or removing a property on FAssetDataC2PA still reads back
 * correctly. That tolerance is the reason to serialize by reflection at all, and it is the only thing the reflection
 * system provides on its own. Two things it does not provide have to be supplied here.
 *
 * **The archive has to be able to serialize object references.** FInstancedStruct writes its UScriptStruct as one, and
 * FSoftObjectPath is one, and a plain memory archive rejects both - fatally, on the first byte, rather than by failing
 * the read. So the caller's archive is wrapped in FObjectAndNameAsStringProxyArchive, which writes them as strings.
 * Done here rather than asked of callers, because the signature below accepts exactly the archive that breaks it.
 *
 * **The versions have to travel with the bytes.** Property tags themselves are read differently depending on the
 * engine version, and types we do not own depend on their own custom versions - FInstancedStruct and FSoftObjectPath
 * both do. A memory archive carries neither, and reports the *current* version for any custom version asked of it,
 * so bytes written under an older rule would be reinterpreted under a newer one rather than refused. The envelope
 * records the engine version and every registered custom version, and the load path installs them before reading.
 *
 * @param InAssetData Not const because the reflection system needs a mutable pointer; saving leaves it unchanged.
 */
void SaveAssetData(FArchive& OutArchive, FAssetDataC2PA& InAssetData);

/**
 * Reads back what SaveAssetData wrote.
 *
 * @return Whether the archive was read without error. False where the bytes are not ours, or were written by a build
 * whose envelope this one does not understand - both reported rather than read as something else.
 */
bool LoadAssetData(FArchive& InArchive, FAssetDataC2PA& OutAssetData);

/**
 * @return How many bytes of a payload SaveAssetData spends on the envelope before it reaches the data.
 *
 * For sizing a region that has to be reserved before the payload exists. Everything about the payload other than this and
 * the manifest inside it has to be estimated, so this is measured rather than guessed at. @see FAssetDataEnvelope.
 */
int64 GetEnvelopeSize();
}
