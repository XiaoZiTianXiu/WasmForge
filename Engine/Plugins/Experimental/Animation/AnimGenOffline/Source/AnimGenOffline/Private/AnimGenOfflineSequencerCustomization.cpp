// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineSequencerCustomization.h"

#include "AnimGenOfflineGeneratorSection.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformApplicationMisc.h"
#include "ISequencer.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "SequencerCustomizationManager.h"
#include "SequencerUtilities.h"
#include "Templates/SharedPointer.h"
#include "Templates/Casts.h"

namespace UE::AnimGenOffline
{
	ESequencerPasteSupport GetAnimGenOfflinePasteSupport(ISequencer& Sequencer, const FString& ClipboardText)
	{
		const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = Sequencer.GetViewModel()->GetSelection();
		if (Selection->Outliner.Num() == 0)
		{
			return ESequencerPasteSupport::All;
		}
		for (const UE::Sequencer::FViewModelPtr& Node : Selection->Outliner)
		{
			const UE::Sequencer::FChannelGroupModel* Group = Node->CastThis<UE::Sequencer::FChannelGroupModel>();
			if (!Group || Group->GetChannels().IsEmpty())
			{
				return ESequencerPasteSupport::All;
			}
			for (const UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::FChannelModel>& WeakChannel : Group->GetChannels())
			{
				const UE::Sequencer::TViewModelPtr<UE::Sequencer::FChannelModel> Channel = WeakChannel.Pin();
				if (!Channel || !Cast<UAnimGenOfflineGeneratorSection>(Channel->GetSection()))
				{
					return ESequencerPasteSupport::All;
				}
			}
		}
		if (FSequencerUtilities::CanPasteBindings(Sequencer.AsShared(), ClipboardText) ||
			FSequencerUtilities::CanPasteTracks(ClipboardText) ||
			FSequencerUtilities::CanPasteSections(ClipboardText) ||
			FSequencerUtilities::CanPasteDecorations(ClipboardText) ||
			FSequencerUtilities::CanPasteFolders(ClipboardText))
		{
			return ESequencerPasteSupport::All;
		}
		return ESequencerPasteSupport::All & ~ESequencerPasteSupport::Decorations;
	}

	namespace
	{
		class FAnimGenOfflineSequencerCustomization : public ISequencerCustomization
		{
		public:
			virtual void RegisterSequencerCustomization(FSequencerCustomizationBuilder& Builder) override
			{
				const TWeakPtr<ISequencer> WeakSequencer = Builder.GetSequencer().AsShared();
				FSequencerCustomizationInfo Customization;
				Customization.OnPaste = FOnSequencerPaste::CreateLambda([WeakSequencer]()
				{
					const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
					if (!Sequencer)
					{
						return ESequencerPasteSupport::All;
					}
					FString ClipboardText;
					FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
					return GetAnimGenOfflinePasteSupport(*Sequencer, ClipboardText);
				});
				Builder.AddCustomization(Customization);
			}

			virtual void UnregisterSequencerCustomization() override
			{
			}
		};
	}

	ISequencerCustomization* CreateAnimGenOfflineSequencerCustomization()
	{
		return new FAnimGenOfflineSequencerCustomization();
	}
}
