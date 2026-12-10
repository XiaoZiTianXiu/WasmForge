// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class IInterface_AssetUserData;
class UObject;
class UPackage;
class UProvenanceAssetUserData;

namespace UE::AssetProvenance::ProvenanceUserDataUtils
{
/**
 * @return The object in InPackage that carries the package's provenance user data, or null if no object in it does.
 *
 * Only one object in a package may carry provenance data, so asking the package rather than a single object is what
 * tells a caller holding some other object in that package that the data is not its to read or replace.
 */
UObject* FindProvenanceUserDataOwner(const UPackage& InPackage);

/**
 * @return The provenance user data already attached to InAsset, or null if it has none - including when InAsset does
 * not support asset user data at all.
 */
UProvenanceAssetUserData* FindProvenanceUserData(UObject& InAsset);

/**
 * @return The asset user data provenance payloads are stored on, adding it to InUserDataOwner if it has none yet.
 *
 * Added to, and owned by, the object implementing the interface. Taking the interface rather than the asset is what
 * keeps those two the same object: the reference is also the caller's proof that the asset can carry user data, which
 * is a question this cannot answer for itself.
 */
UProvenanceAssetUserData& FindOrAddProvenanceUserData(IInterface_AssetUserData& InUserDataOwner);
}
