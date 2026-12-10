// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Misc/FrameNumber.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API ANIMGENOFFLINE_API

class FControlRigEditMode;
class FMenuBuilder;
class ISequencer;
class UAnimGenOfflineGeneratorSection;
class UAnimGenOfflinePoseGenerator;

namespace UE::AnimGenOffline
{
	// What pose generator editors get when extending the level viewport TAB menu: the selected actors' Generated
	// Animation sections handled by one editor class. Weak pointers because the menu can outlive the sections.
	struct FAnimGenOfflineActorTabMenuContext
	{
		TWeakPtr<ISequencer> Sequencer;
		TArray<TWeakObjectPtr<UAnimGenOfflineGeneratorSection>> Sections;

		// Playhead of the focused sequence in its tick resolution. Key adds only target the sections containing it.
		FFrameNumber PlayheadTick;

		UE_API static bool SectionContainsPlayhead(const UAnimGenOfflineGeneratorSection& Section, FFrameNumber PlayheadTick);

		// True when any live section whose generator passes Filter contains the playhead. Drives entry visibility.
		UE_API bool AnySectionAtPlayhead(TFunctionRef<bool(const UAnimGenOfflinePoseGenerator&)> Filter) const;
	};

	class FAnimGenOfflineActorTabMenu
	{
	public:
		// Bound to FControlRigEditMode::OnExtendTabMenu. Adds actions for characters selected in the viewport or Sequencer,
		// including those whose rig has selected controls, when they own generator sections in the level sequencer.
		static void Extend(FMenuBuilder& MenuBuilder, FControlRigEditMode& EditMode);

		// Shared body of the "add key at playhead" entries. Calls AddKey on every live context section containing the
		// playhead whose generator passes Filter, in one transaction, cancelled if none was added. Returns keys added.
		UE_API static int32 AddKeysAtPlayhead(const FAnimGenOfflineActorTabMenuContext& Context,
		                                      const FText& TransactionText,
		                                      TFunctionRef<bool(const UAnimGenOfflinePoseGenerator&)> Filter,
		                                      TFunctionRef<bool(ISequencer&, UAnimGenOfflineGeneratorSection&)> AddKey);

	private:
		// Generator sections of selected Sequencer bindings and viewport actors, including actors with selected rig controls.
		// Deduplicated in selection order.
		static void CollectSelectedActorSections(ISequencer& Sequencer, FControlRigEditMode& EditMode,
		                                         TArray<UAnimGenOfflineGeneratorSection*>& OutSections);

		// Generate and target transform entries, above the generator-specific ones.
		static void AddBuiltInEntries(FMenuBuilder& MenuBuilder, const FAnimGenOfflineActorTabMenuContext& Context);

		// Calls ExtendActorTabMenu once per pose generator editor class, with that class's sections of the context.
		static void AddGeneratorEntries(FMenuBuilder& MenuBuilder, const FAnimGenOfflineActorTabMenuContext& Context);

		// Clear Animation(s) behind a separator at the bottom, only when a section holds generated animation data.
		static void AddClearEntry(FMenuBuilder& MenuBuilder, const FAnimGenOfflineActorTabMenuContext& Context);
	};
} // namespace UE::AnimGenOffline

#undef UE_API
