// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Provenance/Interface/Asset/EUnstorableSensitiveDataOutcome.h"
#include "Provenance/Interface/Asset/UnstorableSensitiveData.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/SoftObjectPath.h"

class SNotificationItem;

namespace UE::AssetProvenance { class IUnrealAssetProvenanceManager; }

namespace UE::AssetProvenanceUI
{
/** Tells the user when an asset's sensitive provenance data had nowhere to be stored, so it was left out or not signed. */
class FUnstorableSensitiveDataNotifier : public FNoncopyable
{
public:

	/** @param InManager Whose OnSensitiveDataUnstorable is reported. */
	explicit FUnstorableSensitiveDataNotifier(AssetProvenance::IUnrealAssetProvenanceManager& InManager UE_LIFETIMEBOUND);
	~FUnstorableSensitiveDataNotifier();

private:

	AssetProvenance::IUnrealAssetProvenanceManager& Manager;

	/** The notification on screen. Further reports with the same outcome update it rather than posting another, e.g. during a batch export. */
	TWeakPtr<SNotificationItem> Notification;

	/** What Notification reports. */
	AssetProvenance::EUnstorableSensitiveDataOutcome NotifiedOutcome = AssetProvenance::EUnstorableSensitiveDataOutcome::NotSigned;

	/** The assets reported since Notification was posted. */
	TSet<FSoftObjectPath> ReportedAssets;

	void HandleSensitiveDataUnstorable(const AssetProvenance::FUnstorableSensitiveData& InUnstorable);
};
}
