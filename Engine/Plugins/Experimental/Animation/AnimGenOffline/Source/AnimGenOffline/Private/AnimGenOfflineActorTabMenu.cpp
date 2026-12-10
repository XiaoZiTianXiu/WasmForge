// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineActorTabMenu.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineDrawSplineTool.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineStyle.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Components/SceneComponent.h"
#include "ControlRig.h"
#include "EditMode/ControlRigEditMode.h"
#include "Editor.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/Actor.h"
#include "IControlRigObjectBinding.h"
#include "ISequencer.h"
#include "Rigs/RigHierarchyDefines.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineActorTabMenu"

namespace UE::AnimGenOffline
{
	namespace
	{
		// The context's sections that are still alive, in order. Entries resolve these when executed, so deleted
		// sections drop out.
		void ResolveLiveSections(const FAnimGenOfflineActorTabMenuContext& Context, TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
		{
			OutSections.Reset(Context.Sections.Num());
			for (const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& SectionWeak : Context.Sections)
			{
				if (UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get())
				{
					OutSections.Add(Section);
				}
			}
		}

		bool AnyLiveSection(const FAnimGenOfflineActorTabMenuContext& Context,
		                    TFunctionRef<bool(const UAnimGenOfflineGeneratorSection&)> Predicate)
		{
			for (const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& SectionWeak : Context.Sections)
			{
				const UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
				if (Section && Predicate(*Section))
				{
					return true;
				}
			}
			return false;
		}

		bool SupportsTargetPoses(const UAnimGenOfflinePoseGenerator& Generator)
		{
			return Generator.GetSupportsTargetPoses();
		}

		// Target transform keys are only consumed while the generator is not following the sequencer trajectory, so the
		// entry hides when a key would change nothing.
		bool SupportsTargetTransforms(const UAnimGenOfflinePoseGenerator& Generator)
		{
			return Generator.GetSupportsTargetPoses() && Generator.GetUsesTargetTransforms();
		}

		struct FTargetKeyChannelEntry
		{
			FName Id;
			FText Label;
			FName ChannelName;
			uint32 SortOrder = 0;
			TArray<TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>> Tracks;
		};

		void CollectTargetKeyChannels(const FAnimGenOfflineActorTabMenuContext& Context,
			TArray<FTargetKeyChannelEntry>& OutEntries)
		{
			OutEntries.Reset();
			TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
			for (const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& SectionWeak : Context.Sections)
			{
				UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
				UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
				if (!Generator || !FAnimGenOfflineActorTabMenuContext::SectionContainsPlayhead(*Section, Context.PlayheadTick))
				{
					continue;
				}

				Generator->GetPoseTargetChannels(TargetChannels);
				const FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
				const TArrayView<FMovieSceneAudioTriggerChannel*> Channels = ChannelProxy.GetChannels<FMovieSceneAudioTriggerChannel>();
				const TArrayView<const FMovieSceneChannelMetaData> ChannelMetaData = ChannelProxy.GetMetaData<FMovieSceneAudioTriggerChannel>();
				for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
				{
					const FMovieSceneChannelMetaData& MetaData = ChannelMetaData[ChannelIndex];
					if (!MetaData.bEnabled)
					{
						continue;
					}

					const FAnimGenOfflinePoseTargetChannel* TargetChannel = TargetChannels.FindByPredicate(
						[Channel = Channels[ChannelIndex]](const FAnimGenOfflinePoseTargetChannel& Candidate)
						{
							return Candidate.Channel == Channel;
						});
					if (!TargetChannel || TargetChannel->Id.IsNone())
					{
						continue;
					}

					const FName ChannelId = TargetChannel->Id;
					FTargetKeyChannelEntry* ExistingEntry = OutEntries.FindByPredicate([ChannelId](const FTargetKeyChannelEntry& Entry)
						{
							return Entry.Id == ChannelId;
						});
					if (!ExistingEntry)
					{
						ExistingEntry = &OutEntries.AddDefaulted_GetRef();
						ExistingEntry->Id = ChannelId;
					}
					if (ExistingEntry->Label.IsEmpty() || MetaData.SortOrder < ExistingEntry->SortOrder)
					{
						ExistingEntry->Label = MetaData.DisplayText;
						ExistingEntry->ChannelName = MetaData.Name;
						ExistingEntry->SortOrder = MetaData.SortOrder;
					}
					if (UAnimGenOfflineGeneratorTrack* Track = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>())
					{
						ExistingEntry->Tracks.AddUnique(Track);
					}
				}
			}

			OutEntries.Sort([](const FTargetKeyChannelEntry& Left, const FTargetKeyChannelEntry& Right)
				{
					return Left.SortOrder == Right.SortOrder
						? Left.ChannelName.LexicalLess(Right.ChannelName)
						: Left.SortOrder < Right.SortOrder;
				});
		}

		bool AreAutoKeyTracksEnabled(const FTargetKeyChannelEntry& Entry)
		{
			bool bHasLiveTrack = false;
			for (const TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>& TrackWeak : Entry.Tracks)
			{
				const UAnimGenOfflineGeneratorTrack* Track = TrackWeak.Get();
				if (!Track)
				{
					continue;
				}
				bHasLiveTrack = true;
				const bool bEnabled = Track->ShouldAutoKeyChannel(Entry.Id);
				if (!bEnabled)
				{
					return false;
				}
			}
			return bHasLiveTrack;
		}

		void ToggleAutoKeyTracks(const FTargetKeyChannelEntry& Entry)
		{
			const bool bEnabled = !AreAutoKeyTracksEnabled(Entry);
			const FScopedTransaction Transaction(LOCTEXT("SetAutoKeyChannels", "Set Auto Key Channels"));
			for (const TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>& TrackWeak : Entry.Tracks)
			{
				UAnimGenOfflineGeneratorTrack* Track = TrackWeak.Get();
				if (!Track)
				{
					continue;
				}
				Track->Modify();
				Track->SetAutoKeyChannel(Entry.Id, bEnabled);
			}
		}

		void AddTargetKeyEntries(FMenuBuilder& MenuBuilder, const FAnimGenOfflineActorTabMenuContext& Context,
			const TArray<FTargetKeyChannelEntry>& Entries)
		{
			if (Entries.IsEmpty())
			{
				return;
			}

			MenuBuilder.AddSubMenu(
				LOCTEXT("AddKeyMenu", "Add Key"),
				LOCTEXT("AddKeyMenuTooltip", "Add a pose target key at the playhead."),
				FNewMenuDelegate::CreateLambda([Context, Entries](FMenuBuilder& SubMenuBuilder)
					{
						for (const FTargetKeyChannelEntry& Entry : Entries)
						{
							const FName ChannelId = Entry.Id;
							const FText TransactionText = FText::Format(LOCTEXT("AddPoseTargetKeyTransaction", "Add {0} Key"), Entry.Label);
							SubMenuBuilder.AddMenuEntry(
								Entry.Label,
								FText::Format(LOCTEXT("AddPoseTargetKeyTooltip", "Key the {0} pose target at the playhead."), Entry.Label),
								FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
								FUIAction(FExecuteAction::CreateLambda([Context, ChannelId, TransactionText]()
									{
										FAnimGenOfflineActorTabMenu::AddKeysAtPlayhead(Context, TransactionText, &SupportsTargetPoses,
											[ChannelId](ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
											{
												return AddPoseTargetChannelKeyAtPlayhead(Sequencer, Section, ChannelId);
											});
									})));
						}
					}),
				/*bInOpenSubMenuOnClick*/ false,
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"));
		}

		void AddAutoKeyChannelEntries(FMenuBuilder& MenuBuilder, const TArray<FTargetKeyChannelEntry>& Entries)
		{
			if (Entries.IsEmpty())
			{
				return;
			}

			MenuBuilder.AddSubMenu(
				LOCTEXT("AutoKeyChannelsMenu", "Auto Key Channels"),
				LOCTEXT("AutoKeyChannelsMenuTooltip", "Choose which target channels receive keys when posing a Control Rig without selected target channels."),
				FNewMenuDelegate::CreateLambda([Entries](FMenuBuilder& SubMenuBuilder)
					{
						for (const FTargetKeyChannelEntry& Entry : Entries)
						{
							SubMenuBuilder.AddMenuEntry(
								Entry.Label,
								FText::Format(LOCTEXT("AutoKeyChannelTooltip", "Automatically key the {0} target when posing the Control Rig."), Entry.Label),
								FSlateIcon(),
								FUIAction(
									FExecuteAction::CreateLambda([Entry]()
										{
											ToggleAutoKeyTracks(Entry);
										}),
									FCanExecuteAction(),
									FIsActionChecked::CreateLambda([Entry]()
										{
											return AreAutoKeyTracksEnabled(Entry);
										})),
								NAME_None,
								EUserInterfaceActionType::ToggleButton);
						}
					}),
				/*bInOpenSubMenuOnClick*/ false,
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Sequencer.ToggleAutoKeyEnabled"));
		}
	}

	bool FAnimGenOfflineActorTabMenuContext::SectionContainsPlayhead(const UAnimGenOfflineGeneratorSection& Section, FFrameNumber PlayheadTick)
	{
		return Section.GetRange().Contains(PlayheadTick);
	}

	bool FAnimGenOfflineActorTabMenuContext::AnySectionAtPlayhead(TFunctionRef<bool(const UAnimGenOfflinePoseGenerator&)> Filter) const
	{
		return AnyLiveSection(*this, [this, &Filter](const UAnimGenOfflineGeneratorSection& Section)
			{
				const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
				return Generator && SectionContainsPlayhead(Section, PlayheadTick) && Filter(*Generator);
			});
	}

	void FAnimGenOfflineActorTabMenu::Extend(FMenuBuilder& MenuBuilder, FControlRigEditMode& EditMode)
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		if (!Sequencer.IsValid())
		{
			return;
		}

		TArray<UAnimGenOfflineGeneratorSection*> Sections;
		CollectSelectedActorSections(*Sequencer, EditMode, Sections);
		if (Sections.IsEmpty())
		{
			return;
		}

		FAnimGenOfflineActorTabMenuContext Context;
		Context.Sequencer = Sequencer;
		Context.Sections.Reserve(Sections.Num());
		for (UAnimGenOfflineGeneratorSection* Section : Sections)
		{
			Context.Sections.Add(Section);
		}
		Context.PlayheadTick = Sequencer->GetLocalTime().Time.FloorToFrame();

		// Divide from the space picker and utility actions above, when there are any.
		if (MenuBuilder.GetMultiBox()->GetBlocks().Num() > 0)
		{
			MenuBuilder.AddSeparator();
		}

		MenuBuilder.AddSubMenu(
			LOCTEXT("TabMenuSubMenu", "AnimGenOffline"),
			LOCTEXT("TabMenuSubMenuTooltip", "Actions for the selected actor's Generated Animation sections."),
			FNewMenuDelegate::CreateLambda([Context](FMenuBuilder& SubMenuBuilder)
				{
					// Both target channel submenus share one scan of the context sections' channel proxies.
					TArray<FTargetKeyChannelEntry> TargetKeyChannels;
					CollectTargetKeyChannels(Context, TargetKeyChannels);

					AddBuiltInEntries(SubMenuBuilder, Context);
					AddTargetKeyEntries(SubMenuBuilder, Context, TargetKeyChannels);
					AddAutoKeyChannelEntries(SubMenuBuilder, TargetKeyChannels);
					AddGeneratorEntries(SubMenuBuilder, Context);
					AddClearEntry(SubMenuBuilder, Context);

					UAnimGenOfflineGeneratorSection* FirstSection = nullptr;
					for (const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& SectionWeak : Context.Sections)
					{
						UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
						if (Section && Section->HasStartFrame() &&
							(!FirstSection || Section->GetInclusiveStartFrame() < FirstSection->GetInclusiveStartFrame()))
						{
							FirstSection = Section;
						}
					}
					SubMenuBuilder.AddSeparator();
					AddDrawSplineMenuEntry(SubMenuBuilder, Context.Sequencer, FirstSection);
				}),
			/*bInOpenSubMenuOnClick*/ false,
			FSlateIcon(FAnimGenOfflineStyle::Get().GetStyleSetName(), "AnimGenOffline.ToolsMenuIcon"));
	}

	int32 FAnimGenOfflineActorTabMenu::AddKeysAtPlayhead(const FAnimGenOfflineActorTabMenuContext& Context,
	                                                     const FText& TransactionText,
	                                                     TFunctionRef<bool(const UAnimGenOfflinePoseGenerator&)> Filter,
	                                                     TFunctionRef<bool(ISequencer&, UAnimGenOfflineGeneratorSection&)> AddKey)
	{
		const TSharedPtr<ISequencer> Sequencer = Context.Sequencer.Pin();
		if (!Sequencer.IsValid() || !Sequencer->IsAllowedToChange())
		{
			return 0;
		}

		FScopedTransaction Transaction(TransactionText);

		int32 NumKeysAdded = 0;
		for (const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& SectionWeak : Context.Sections)
		{
			UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
			const UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
			if (!Generator || !FAnimGenOfflineActorTabMenuContext::SectionContainsPlayhead(*Section, Context.PlayheadTick) || !Filter(*Generator))
			{
				continue;
			}

			if (AddKey(*Sequencer, *Section))
			{
				NumKeysAdded++;
			}
		}

		if (NumKeysAdded == 0)
		{
			Transaction.Cancel();
			return 0;
		}

		// The EdMode keys the authoring rig pins for new target keys only while a transaction is open, so notify before
		// this one closes and the pins undo together with the keys.
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		return NumKeysAdded;
	}

	void FAnimGenOfflineActorTabMenu::CollectSelectedActorSections(ISequencer& Sequencer, FControlRigEditMode& EditMode,
	                                                               TArray<UAnimGenOfflineGeneratorSection*>& OutSections)
	{
		TArray<AActor*> Actors;
		if (GEditor)
		{
			if (USelection* SelectedActors = GEditor->GetSelectedActors())
			{
				SelectedActors->GetSelectedObjects<AActor>(Actors);
			}
		}

		// Selecting a rig control usually deselects the actor, so the actor bound to a rig with selected controls
		// counts too.
		for (const TWeakObjectPtr<UControlRig>& ControlRigWeak : EditMode.GetControlRigs())
		{
			UControlRig* ControlRig = ControlRigWeak.Get();
			if (!ControlRig || !EditMode.AreRigElementsSelected(static_cast<uint32>(ERigElementType::Control), ControlRig))
			{
				continue;
			}

			const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRig->GetObjectBinding();
			const USceneComponent* BoundComponent = ObjectBinding.IsValid() ? Cast<USceneComponent>(ObjectBinding->GetBoundObject()) : nullptr;
			AActor* BoundActor = BoundComponent ? BoundComponent->GetOwner() : nullptr;
			if (BoundActor)
			{
				Actors.AddUnique(BoundActor);
			}
		}

		TArray<FGuid> BindingGuids;
		Sequencer.GetSelectedObjects(BindingGuids);
		for (AActor* Actor : Actors)
		{
			const FGuid BindingGuid = FAnimGenOfflineEditorHelpers::GetBindingGuidForActor(Sequencer, Actor);
			if (BindingGuid.IsValid())
			{
				BindingGuids.AddUnique(BindingGuid);
			}
		}

		TArray<UAnimGenOfflineGeneratorSection*> BindingSections;
		for (const FGuid& BindingGuid : BindingGuids)
		{
			if (!BindingGuid.IsValid())
			{
				continue;
			}

			BindingSections.Reset();
			FAnimGenOfflineEditorHelpers::CollectAllGeneratorSectionsForBinding(Sequencer, BindingGuid, BindingSections);
			for (UAnimGenOfflineGeneratorSection* Section : BindingSections)
			{
				if (Section)
				{
					OutSections.AddUnique(Section);
				}
			}
		}
	}

	void FAnimGenOfflineActorTabMenu::AddBuiltInEntries(FMenuBuilder& MenuBuilder, const FAnimGenOfflineActorTabMenuContext& Context)
	{
		const bool bPlural = Context.Sections.Num() > 1;

		MenuBuilder.AddMenuEntry(
			bPlural ? LOCTEXT("GenerateAnimationsMenu", "Generate Animations") : LOCTEXT("GenerateAnimationMenu", "Generate Animation"),
			LOCTEXT("GenerateAnimationsMenuTooltip", "Generates the selected actor's outdated animations. Sections that are up to date are left alone."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh"),
			FUIAction(
				FExecuteAction::CreateLambda([Context]()
					{
						const TSharedPtr<ISequencer> Sequencer = Context.Sequencer.Pin();
						if (!Sequencer.IsValid())
						{
							return;
						}

						TArray<UAnimGenOfflineGeneratorSection*> Sections;
						ResolveLiveSections(Context, Sections);
						FAnimGenOfflineEditorHelpers::GenerateAnimations(*Sequencer, Sections);
					}),
				FCanExecuteAction::CreateLambda([Context]()
					{
						return AnyLiveSection(Context, [](const UAnimGenOfflineGeneratorSection& Section)
							{
								return Section.CanGenerateAnimation() && Section.GetNeedsRegenerate();
							});
					})
			));

		MenuBuilder.AddSeparator();

		MenuBuilder.AddMenuEntry(
			LOCTEXT("AddTargetTransformMenu", "Add Target Transform Key"),
			LOCTEXT("AddTargetTransformMenuTooltip", "Keys the visible character's world position and facing as a target transform at the playhead, in every section of the selected actor spanning it."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
			FUIAction(
				FExecuteAction::CreateLambda([Context]()
					{
						AddKeysAtPlayhead(Context, LOCTEXT("AddTargetTransformTransaction", "Add Target Transform Key"),
							&SupportsTargetTransforms, &AddTargetTransformKeyAtPlayhead);
					}),
				FCanExecuteAction(),
				FGetActionCheckState(),
				FIsActionButtonVisible::CreateLambda([Context]()
					{
						return Context.AnySectionAtPlayhead(&SupportsTargetTransforms);
					})
			),
			"AnimGenOffline.AddTargetTransformKey"
		);
	}

	void FAnimGenOfflineActorTabMenu::AddClearEntry(FMenuBuilder& MenuBuilder, const FAnimGenOfflineActorTabMenuContext& Context)
	{
		// Decided at build time, the menu is rebuilt on every TAB press and the separator has to go with the entry.
		const bool bAnyGeneratedAnimation = AnyLiveSection(Context, [](const UAnimGenOfflineGeneratorSection& Section)
			{
				return Section.GetPoseGenerator() != nullptr && Section.GetFrameData().IsValid();
			});
		if (!bAnyGeneratedAnimation)
		{
			return;
		}

		MenuBuilder.AddSeparator();
		MenuBuilder.AddMenuEntry(
			Context.Sections.Num() > 1 ? LOCTEXT("ClearAnimationsMenu", "Clear Animations") : LOCTEXT("ClearAnimationMenu", "Clear Animation"),
			LOCTEXT("ClearAnimationsMenuTooltip", "Clears the generated animations of the selected actor."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
			FUIAction(FExecuteAction::CreateLambda([Context]()
				{
					TArray<UAnimGenOfflineGeneratorSection*> Sections;
					ResolveLiveSections(Context, Sections);
					FAnimGenOfflineEditorHelpers::ClearAnimationsWithNotification(Sections);
				})));
	}

	void FAnimGenOfflineActorTabMenu::AddGeneratorEntries(FMenuBuilder& MenuBuilder, const FAnimGenOfflineActorTabMenuContext& Context)
	{
		struct FEditorClassGroup
		{
			UAnimGenOfflinePoseGeneratorEditor* Editor = nullptr;
			TArray<TWeakObjectPtr<UAnimGenOfflineGeneratorSection>> Sections;
		};
		TArray<FEditorClassGroup, TInlineAllocator<4>> Groups;

		for (const TWeakObjectPtr<UAnimGenOfflineGeneratorSection>& SectionWeak : Context.Sections)
		{
			UAnimGenOfflineGeneratorSection* Section = SectionWeak.Get();
			UAnimGenOfflinePoseGenerator* Generator = Section ? Section->GetPoseGenerator() : nullptr;
			UAnimGenOfflinePoseGeneratorEditor* Editor = Generator ? FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Generator) : nullptr;
			if (!Editor)
			{
				continue;
			}

			FEditorClassGroup* Group = Groups.FindByPredicate([Editor](const FEditorClassGroup& ExistingGroup)
				{
					return ExistingGroup.Editor->GetClass() == Editor->GetClass();
				});
			if (!Group)
			{
				Group = &Groups.AddDefaulted_GetRef();
				Group->Editor = Editor;
			}
			Group->Sections.Add(Section);
		}

		for (FEditorClassGroup& Group : Groups)
		{
			FAnimGenOfflineActorTabMenuContext GroupContext;
			GroupContext.Sequencer = Context.Sequencer;
			GroupContext.PlayheadTick = Context.PlayheadTick;
			GroupContext.Sections = MoveTemp(Group.Sections);
			Group.Editor->ExtendActorTabMenu(MenuBuilder, GroupContext);
		}
	}
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
