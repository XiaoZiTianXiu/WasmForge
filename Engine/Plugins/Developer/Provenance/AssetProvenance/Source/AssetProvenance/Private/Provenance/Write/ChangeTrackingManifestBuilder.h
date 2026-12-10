// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Attribute.h"
#include "Provenance/Interface/Write/IManifestBuilder.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
/**
 * Notices whether anything was recorded through it, so that a scope knows whether it has to write anything back.
 *
 * **Only handed out by FUnrealAssetEditScope::EditWorkingManifest.** Recording that the access layer does on its
 * own account deliberately bypasses this. @see IUnrealAssetProvenanceManager::FindProvenance.
 */
class FChangeTrackingManifestBuilder : public IManifestBuilder, public FNoncopyable
{
public:

	/**
	 * @param InInner Fetches the standard's own builder on demand, since the provenance it reads from can be destroyed while this edit is still open.
	 */
	explicit FChangeTrackingManifestBuilder(TAttribute<IManifestBuilder*> InInner)
		: Inner(MoveTemp(InInner))
	{}

	/** @return Whether anything was recorded through this builder and accepted. */
	bool HasChanges() const { return bHasChanges; }

	/**
	 * Forgets what was recorded, for a caller that has since persisted it by other means.
	 *
	 * Signing is the case that needs it: it writes the provenance data into the package itself, so writing it again
	 * afterwards would rewrite the region the signature was computed against.
	 */
	void MarkPersisted() { bHasChanges = false; }

	//~ Begin IManifestBuilder Interface
	virtual bool AddPlacedAction(TFunctionRef<void(IActionBuilder&)> InBuild, EPlacedSourceType InSourceType) override;
	virtual bool AddEditByHuman(TFunctionRef<void(IActionMetaDataBuilder&)> InBuild, EHumanEditType InEditType) override;
	virtual bool AddEditByAI(TFunctionRef<void(IActionMetaDataBuilder&)> InBuild, EGenerativeEditType InEditType, TOptional<FAIUsageDisclosure> InDisclosure = {}, TOptional<FPromptArgs> InPrompt = {}) override;
	virtual EUpdateAssetInfoResult UpdateUnrealAssetInfo(const FUnrealAssetInfo& InAssetInfo, EUpdateAssetInfoFlags InFlags = EUpdateAssetInfoFlags::Default) override;
	virtual bool SetThumbnail(FMemoryView InImage, FStringView InMimeType) override;
	//~ End IManifestBuilder Interface

private:

	TAttribute<IManifestBuilder*> Inner;

	/** Whether the provenance data now says something the asset does not carry yet. */
	bool bHasChanges = false;
};
}
