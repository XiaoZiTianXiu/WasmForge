// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Notify/UAFNotifyAssetInfo.h"

#include "Animation/AnimComposite.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Logging/StructuredLog.h"
#include "UAF/Notify/UAFSpawnModifierNotifyState.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotifyAssetInfo)

namespace UE::UAF::Notify
{
	namespace Private
	{
		static bool HasNeedsImplicitInjectionSiteFlag(const UAnimationAsset& Asset)
		{
			const UUAFNotifyAssetInfo* AssetInfo = Asset.FindMetaDataByClass<UUAFNotifyAssetInfo>();
			return AssetInfo != nullptr && AssetInfo->bNeedsImplicitInjectionSite;
		}

		// Follows composites inside the track. The engine refuses a composite that contains itself, so this ends.
		static bool PlaysFlaggedAsset(const FAnimTrack& Track, const UAnimationAsset& Owner)
		{
			return Track.AnimSegments.ContainsByPredicate([&Owner](const FAnimSegment& Segment)
			{
				const UAnimSequenceBase* SegmentAsset = Segment.GetAnimReference();
				return SegmentAsset != nullptr && SegmentAsset != &Owner && NeedsImplicitInjectionSite(*SegmentAsset);
			});
		}

		static bool HasUntaggedSpawnModifierNotify(const UAnimSequenceBase& Asset)
		{
			return Asset.Notifies.ContainsByPredicate([](const FAnimNotifyEvent& Notify)
			{
				const UUAFSpawnModifierNotifyState* SpawnNotify = Cast<UUAFSpawnModifierNotifyState>(Notify.NotifyStateClass);
				return SpawnNotify != nullptr && !SpawnNotify->SiteTag.IsValid();
			});
		}
	}

	bool NeedsImplicitInjectionSite(const UAnimationAsset& Asset)
	{
		if (Private::HasNeedsImplicitInjectionSiteFlag(Asset))
		{
			return true;
		}

		// The notifies of the sequences a composite or a montage plays fire with it, so a flagged one needs the site around its player.
		if (const UAnimComposite* Composite = Cast<UAnimComposite>(&Asset))
		{
			return Private::PlaysFlaggedAsset(Composite->AnimationTrack, Asset);
		}
		if (const UAnimMontage* Montage = Cast<UAnimMontage>(&Asset))
		{
			for (const FSlotAnimationTrack& SlotTrack : Montage->SlotAnimTracks)
			{
				if (Private::PlaysFlaggedAsset(SlotTrack.AnimTrack, Asset))
				{
					return true;
				}
			}
		}
		return false;
	}

	bool UpdateNotifyAssetInfo(UAnimSequenceBase& Asset)
	{
		const bool bNeedsImplicitInjectionSite = Private::HasUntaggedSpawnModifierNotify(Asset);

		if (Asset.IsA<UAnimMontage>())
		{
			// The notifies on a montage's own tracks are dispatched by the montage component, outside the graph, with no site.
			if (bNeedsImplicitInjectionSite)
			{
				UE_LOGFMT(LogAnimation, Warning,
					"A UAF spawn modifier notify state on a notify track of montage '{Asset}' names no SiteTag. Those notifies have no implicit injection site: set a SiteTag, or put the state on the sequence the montage plays.",
					("Asset", Asset.GetPathName()));
			}
			return false;
		}

		// The info exists only on an asset that needs a site, so an asset that stops needing one carries nothing.
		UUAFNotifyAssetInfo* AssetInfo = Asset.FindMetaDataByClass<UUAFNotifyAssetInfo>();
		if (bNeedsImplicitInjectionSite)
		{
			if (AssetInfo == nullptr)
			{
				AssetInfo = NewObject<UUAFNotifyAssetInfo>(&Asset, NAME_None, Asset.GetMaskedFlags(RF_Transient) | RF_Transactional);
				Asset.AddMetaData(AssetInfo);
			}
			AssetInfo->bNeedsImplicitInjectionSite = true;
		}
		else if (AssetInfo != nullptr)
		{
			Asset.RemoveMetaData(AssetInfo);
		}
		return bNeedsImplicitInjectionSite;
	}
}
