// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/SequencerTrackFilterBase.h"

/** Persistent hide/isolate identity for a Sequencer outliner node. */
struct FSequencerFilterPersistentPath
{
	FString StableRootPath;
	FString SectionDisambiguator;
	FString RelativeSuffix;

	FSequencerFilterPersistentPath() = default;
	FSequencerFilterPersistentPath(FString InStableRootPath, FString InSectionDisambiguator, FString InRelativeSuffix)
		: StableRootPath(MoveTemp(InStableRootPath))
		, SectionDisambiguator(MoveTemp(InSectionDisambiguator))
		, RelativeSuffix(MoveTemp(InRelativeSuffix))
	{}

	friend bool operator==(const FSequencerFilterPersistentPath& InA, const FSequencerFilterPersistentPath& InB)
	{
		return InA.StableRootPath == InB.StableRootPath
			&& InA.SectionDisambiguator == InB.SectionDisambiguator
			&& InA.RelativeSuffix == InB.RelativeSuffix;
	}

	explicit operator bool() const
	{
		return IsValid();
	}

	friend uint32 GetTypeHash(const FSequencerFilterPersistentPath& InPath)
	{
		return HashCombine(
			HashCombine(GetTypeHash(InPath.StableRootPath), GetTypeHash(InPath.SectionDisambiguator)),
			GetTypeHash(InPath.RelativeSuffix)
		);
	}

	bool IsValid() const
	{
		return !StableRootPath.IsEmpty() || !SectionDisambiguator.IsEmpty() || !RelativeSuffix.IsEmpty();
	}
};

class FSequencerTrackFilter_HideIsolate : public FSequencerTrackFilter
{
public:
	static FString StaticName() { return TEXT("HideIsolate"); }

	/** The identity HideTracks and IsolateTracks store for an outliner node, as GetHiddenTrackPaths and GetIsolatedTrackPaths hold it */
	static FSequencerFilterPersistentPath GetPersistentPath(const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension>& InNode);

	FSequencerTrackFilter_HideIsolate(ISequencerTrackFilters& InFilterInterface, TSharedPtr<FFilterCategory> InCategory = nullptr);

	UE_DEPRECATED(5.8, "GetHiddenTracks() is deprecated. Use GetHiddenTrackPaths() instead")
	const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>>& GetHiddenTracks() const;
	UE_DEPRECATED(5.8, "GetIsolatedTracks() is deprecated. Use GetIsolatedTrackPaths() instead")
	const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>>& GetIsolatedTracks() const;

	const TSet<FSequencerFilterPersistentPath>& GetHiddenTrackPaths() const;
	const TSet<FSequencerFilterPersistentPath>& GetIsolatedTrackPaths() const;

	SEQUENCER_API void HideTracks(const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>>& InTracks, const bool bInAddToExisting);
	SEQUENCER_API void UnhideTracks(const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>>& InTracks);

	SEQUENCER_API void IsolateTracks(const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>>& InTracks, const bool bInAddToExisting);
	SEQUENCER_API void UnisolateTracks(const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>>& InTracks);

	void IsolateCategoryGroupTracks(const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>>& InTracks
		, const TSet<FName>& InCategoryNames
		, const bool bInAddToExisting);

	SEQUENCER_API void ShowAllTracks();

	bool HasHiddenTracks() const;
	bool HasIsolatedTracks() const;
	bool HasHiddenOrIsolatedTracks() const;

	SEQUENCER_API bool IsTrackHidden(const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension>& InTrack) const;
	SEQUENCER_API bool IsTrackIsolated(const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension>& InTrack) const;

	/** Whether InTrack was hidden itself, leaving out an ancestor hidden above it */
	SEQUENCER_API bool IsTrackDirectlyHidden(const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension>& InTrack) const;
	/** Whether InTrack was isolated itself, leaving out an ancestor isolated above it */
	SEQUENCER_API bool IsTrackDirectlyIsolated(const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension>& InTrack) const;

	/**
	 * Returns whether the item passes the parts of this filter that should affect keying.
	 * Isolation is view-only, but hidden items remain excluded.
	 *
	 * @param InItem The item to test against the keying parts of this filter
	 */
	bool PassesFilterForKeying(const FSequencerTrackFilterType& InItem) const;

	void EmptyHiddenTracks(const bool bInBroadcastChange = true);
	void EmptyIsolatedTracks(const bool bInBroadcastChange = true);

	//~ Begin FSequencerTrackFilter
	virtual void BindCommands() override;
	//~ End FSequencerTrackFilter

	//~ Begin FFilterBase
	virtual FText GetDisplayName() const override;
	virtual FText GetToolTipText() const override;
	virtual FSlateIcon GetIcon() const override;
	//~ End FFilterBase

	//~ Begin IFilter
	virtual FString GetName() const override;
	virtual bool PassesFilter(FSequencerTrackFilterType InItem) const override;
	//~ End IFilter

	bool IsActive() const;

private:
	bool HasIsolatedDescendant(const UE::Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension>& InTrack) const;

	void RebuildHiddenTracksCache() const;
	void RebuildIsolatedTracksCache() const;

	/** Track outliner paths that are being hidden from view */
	TSet<FSequencerFilterPersistentPath> HiddenTracks;

	/** Track outliner paths that are being isolated in the view */
	TSet<FSequencerFilterPersistentPath> IsolatedTracks;

	/** Old deprecated storage of weak pointers that may become stale. */
	mutable TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>> CachedHiddenTracks;
	mutable TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>> CachedIsolatedTracks;

	mutable bool bHiddenTracksCacheDirty = true;
	mutable bool bIsolatedTracksCacheDirty = true;
};
