// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/ProvenanceUserDataUtils.h"

#include "Interfaces/Interface_AssetUserData.h"
#include "Provenance/AssetUserData/ProvenanceAssetUserData.h"
#include "Templates/Casts.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"

namespace UE::AssetProvenance::ProvenanceUserDataUtils
{
UObject* FindProvenanceUserDataOwner(const UPackage& InPackage)
{
	UObject* Owner = nullptr;
	const auto FindOwner = [&Owner](UObject* InObject)
	{
		if (!FindProvenanceUserData(*InObject))
		{
			return true;
		}

		Owner = InObject;
		return false;
	};

	// Defaults and archetypes are skipped: provenance describes the asset a user made, and a template carrying a copied
	// payload is not something anything may read or write through.
	constexpr EObjectFlags ExcludedFlags = RF_ClassDefaultObject | RF_ArchetypeObject;
	ForEachObjectWithPackage(&InPackage, FindOwner, EGetObjectsFlags::IncludeNestedObjects, ExcludedFlags, EInternalObjectFlags::Garbage);

	return Owner;
}

UProvenanceAssetUserData* FindProvenanceUserData(UObject& InAsset)
{
	IInterface_AssetUserData* const UserDataOwner = Cast<IInterface_AssetUserData>(&InAsset);
	return UserDataOwner ? UserDataOwner->GetAssetUserData<UProvenanceAssetUserData>() : nullptr;
}

UProvenanceAssetUserData& FindOrAddProvenanceUserData(IInterface_AssetUserData& InUserDataOwner)
{
	UProvenanceAssetUserData* const ExistingUserData = InUserDataOwner.GetAssetUserData<UProvenanceAssetUserData>();
	if (ExistingUserData)
	{
		return *ExistingUserData;
	}

	// The asset user data is outered to the object it is added to: it is held as an instanced subobject of the asset
	// that owns it, so outering it anywhere else would leave the payload owned by something other than the asset
	// carrying it. Checked rather than tested, because a null outer would put the payload in the transient package
	// instead of failing, and an interface reference reached through a live object always recovers that object.
	UObject* const Owner = CastChecked<UObject>(&InUserDataOwner);
	UProvenanceAssetUserData* const NewUserData = NewObject<UProvenanceAssetUserData>(Owner);
	InUserDataOwner.AddAssetUserData(NewUserData);
	return *NewUserData;
}
}
