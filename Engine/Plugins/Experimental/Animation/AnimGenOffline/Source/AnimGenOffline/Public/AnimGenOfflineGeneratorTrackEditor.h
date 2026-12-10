// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineProgressSmoothing.h"
#include "MovieSceneTrack.h"
#include "Internationalization/Text.h"
#include "ISequencer.h"
#include "ISequencerSection.h"
#include "ISequencerTrackEditor.h"
#include "MovieSceneTrackEditor.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UAnimGenOfflineGeneratorTrack;

namespace UE::AnimGenOffline
{
	class FAnimGenOfflineGeneratorTrackEditor
		: public FMovieSceneTrackEditor
	{
	public:
		explicit FAnimGenOfflineGeneratorTrackEditor(TSharedRef<ISequencer> InSequencer);

		virtual ~FAnimGenOfflineGeneratorTrackEditor() override = default;

		static TSharedRef<ISequencerTrackEditor> CreateTrackEditor(TSharedRef<ISequencer> OwningSequencer);

		//~ Begin ISequencerTrackEditor overrides.
		virtual void OnInitialize() override;
		virtual void OnRelease() override;
		virtual void Tick(float DeltaTime) override;
		virtual void BuildObjectBindingColumnWidgets(TFunctionRef<TSharedRef<SHorizontalBox>()> GetEditBox,
			const UE::Sequencer::TViewModelPtr<UE::Sequencer::FObjectBindingModel>& ObjectBinding,
			const UE::Sequencer::FCreateOutlinerViewParams& InParams, const FName& InColumnName) override;
		virtual void BuildObjectBindingTrackMenu(FMenuBuilder& MenuBuilder, const TArray<FGuid>& ObjectBindings, const UClass* ObjectClass) override;
		virtual TSharedRef<ISequencerSection> MakeSectionInterface(UMovieSceneSection& SectionObject, UMovieSceneTrack& Track,
		                                                           FGuid ObjectBinding) override;
		virtual TSharedPtr<SWidget> BuildOutlinerEditColumnWidget(const FGuid& ObjectBinding, UMovieSceneTrack* Track, const FBuildEditWidgetParams& Params) override;
		virtual bool SupportsSequence(UMovieSceneSequence* InSequence) const override;
		virtual bool SupportsType(TSubclassOf<UMovieSceneTrack> Type) const override;
		virtual bool GetDefaultExpansionState(UMovieSceneTrack* InTrack) const override;
		//~ End ISequencerTrackEditor overrides.

		// Whether the add track menu of a binding offers the Generated Animation track for objects of this class.
		static bool CanAddTrackToBindingClass(const UClass* ObjectClass);

		// Adds a Generated Animation track with its first section to a binding, as the add track menu does. The section has no
		// pose generator and owns the actor only when a character of the binding does. Returns null on failure.
		static UAnimGenOfflineGeneratorSection* AddTrackToBinding(UMovieScene& MovieScene, const FGuid& BindingGuid, ISequencer* Sequencer);

	private:
		void OnAddTrack(FGuid BindingGuid = FGuid()) const;

		// By value because the bindings ride along as a delegate payload, which cannot be a reference.
		void OnAddTrack(TArray<FGuid> ObjectBindings) const;
		static UAnimGenOfflineGeneratorSection* AddNewSection(const UMovieScene* MovieScene, UMovieSceneTrack* Track);

		TArray<TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>> TrajectorySources;
	};


	class FAnimGenOfflineGeneratorSectionEditor
		: public ISequencerSection
		  , public TSharedFromThis<FAnimGenOfflineGeneratorSectionEditor>
	{
		friend class FAnimGenOfflineGeneratorTrackEditor;

	public:
		explicit FAnimGenOfflineGeneratorSectionEditor(UMovieSceneSection& InSection, TWeakPtr<ISequencer> InSequencer = nullptr);
		virtual ~FAnimGenOfflineGeneratorSectionEditor() override;

		//~ Begin ISequencerSection overrides.
		virtual UMovieSceneSection* GetSectionObject() override;
		virtual FText GetSectionTitle() const override;
		virtual FText GetSectionToolTip() const override;
		virtual float GetSectionHeight(const UE::Sequencer::FViewDensityInfo& ViewDensity) const override;
		virtual FMargin GetContentPadding() const override;
		virtual int32 OnPaintSection(FSequencerSectionPainter& Painter) const override;
		virtual TSharedPtr<UE::Sequencer::FChannelModel> ConstructChannelModel(
			FName InChannelName, const FMovieSceneChannelHandle& InChannelHandle) const override;
		virtual void CustomizePropertiesDetailsView(TSharedRef<IDetailsView> DetailsView,
		                                            const FSequencerSectionPropertyDetailsViewCustomizationParams& InParams) const override;
		virtual void BuildSectionContextMenu(FMenuBuilder& MenuBuilder, const FGuid& ObjectBinding) override;
		//~ End ISequencerSection overrides.

		// Where an anim description segment after the first one starts, and whether a longer segment was split there automatically.
		struct FSegmentBorder
		{
			FFrameNumber Tick;
			bool bAutoSplit = false;
		};

		// The borders of the anim description segments in time order. Rebuilt only when what they come from changed.
		TConstArrayView<FSegmentBorder> GetSegmentBorders() const;

	private:
		void OnSectionPropertyChanged(FPropertyChangedEvent& PropertyChangedEvent);
		void InitGenerator() const;

	private:
		// Weak because the section UObject can be deleted or collected while Sequencer still holds
		// this section interface. Every access must handle a stale pointer.
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> WeakSection;
		TWeakPtr<ISequencer> WeakSequencer;
		FDelegateHandle PostPropertyChangedHandle;

		// Worker progress arrives once per diffusion step. Mutable because smoothing advances during const paints.
		mutable FAnimGenOfflineProgressSmoothing ProgressSmoothing;
		mutable FText CachedSectionTitle;
		mutable FTextSnapshot DisplayNameSnapshot;
		mutable FTextSnapshot DescriptionSnapshot;
		mutable FTextSnapshot GenerationPhaseSnapshot;
		mutable TWeakObjectPtr<const UAnimGenOfflinePoseGenerator> TitlePoseGenerator;
		mutable uint8 TitleMovementSource = MAX_uint8;
		mutable bool bTitleSupportsMovementSource = false;

		// The segment borders of the last paint and a hash of the generator, range and anim description they were built from.
		mutable TArray<FSegmentBorder> SegmentBorders;
		mutable uint32 SegmentBorderSourceHash = 0;
		mutable bool bHasSegmentBorderSourceHash = false;
	};
} // namespace UE::AnimGenOffline
