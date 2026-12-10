// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "Delegates/IDelegateInstance.h"
#include "Features/IModularFeature.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FCurveEditor;
class FExtender;
class FMenuBuilder;
class ISequencer;
class SWidget;
class UMovieSceneSequence;
struct EVisibility;

#define UE_API EASECURVETOOL_API

namespace UE::EaseCurveTool
{

class FEaseCurveTool;

/**
 * Singleton class for extending and managing tool instances.
 */
class FEaseCurveToolExtender : IModularFeature
{
public:
	UE_API static FEaseCurveToolExtender& Get();

	virtual ~FEaseCurveToolExtender();

	static FName GetModularFeatureName();

	/** Registers the callbacks this extender needs. Kept out of the constructor, because the extender
	 * is a singleton that outlives a module shutdown and so has to be armed again by the next start. */
	void Startup();

	/** Stops the callbacks into this module and releases the tool instances while the editor is still up.
	 * Does nothing once it has run, so the destructor does not reach the modular feature registry or the
	 * module manager at static destruction time, where neither is guaranteed to still be there. */
	void Shutdown();

	/**
	 * Retrieves the id of the Sequencer type the provided Sequencer is, which is the name of the
	 * settings object it uses. Sequencers of the same type share one settings object, so this does
	 * not tell one of them from another.
	 * @param InSequencer The Sequencer for which the id is being retrieved.
	 * @return The id of the Sequencer type if available, otherwise NAME_None.
	 */
	UE_API static FName GetSequencerTypeId(const ISequencer& InSequencer);

	UE_API static TSharedPtr<FEaseCurveTool> GetToolInstance(const FName InToolId);

	/** Find the tool instance associated with the given Sequencer instance */
	UE_API static TSharedPtr<FEaseCurveTool> FindToolInstance(const TSharedRef<ISequencer>& InSequencer);

	UE_API static TSharedPtr<FEaseCurveTool> FindToolInstanceByCurveEditor(const TSharedRef<FCurveEditor>& InCurveEditor);

	/** Find the tool instances on the Sequencers focused on the sequence. More than one means a caller naming the sequence
	 * cannot tell which selection it means. */
	static TArray<TSharedPtr<FEaseCurveTool>> FindToolInstancesBySequence(const UMovieSceneSequence& InSequence);

	static TSharedRef<SWidget> MakeQuickPresetMenu(const FName InToolId);

protected:
	/** One tool instance and the Sequencer wiring the extender set up for it */
	struct FEaseCurveToolEntry
	{
		FName ToolId;

		TSharedPtr<FEaseCurveTool> Tool;

		TWeakPtr<ISequencer> WeakSequencer;

		FDelegateHandle SequencerClosedHandle;

		TSharedPtr<FExtender> SidebarExtender;
	};

	/** @return The id of the entry for this Sequencer, or NAME_None if one could not be made */
	FName FindOrAddEntryForSequencer(const TSharedRef<ISequencer>& InSequencer);

	/** @return An id no live tool instance is using, or NAME_None if the Sequencer has no settings */
	FName MakeToolInstanceId(const ISequencer& InSequencer) const;

	FEaseCurveToolEntry* FindEntryForSequencer(const ISequencer& InSequencer);

	void RemoveStaleEntries();

	/** @return True always, so the ticker keeps running for the lifetime of the extender */
	bool TickRemoveStaleEntries(const float InDeltaTime);

	void OnSequencerCreated(const TSharedRef<ISequencer> InSequencer);
	void OnSequencerClosed(const TSharedRef<ISequencer> InSequencer, const FName InToolId);

	static void AddSidebarExtension(FEaseCurveToolEntry& InEntry);
	static void RemoveSidebarExtension(FEaseCurveToolEntry& InEntry);

	static void RemoveSequencerClosedHandler(FEaseCurveToolEntry& InEntry);

	static void AddSidebarWidget(FMenuBuilder& MenuBuilder, const FName InToolId);

	static EVisibility GetSidebarVisibility(const FName InToolId);

private:
	/** True between Startup() and Shutdown(), so the teardown the module drives is not run again by the destructor */
	bool bStarted = false;

	FDelegateHandle SequencerCreatedHandle;

	FTSTicker::FDelegateHandle StaleEntryTickerHandle;

	/** One entry per tool instance, keyed by tool id. An entry whose Sequencer was destroyed is
	 * held until the next sweep. */
	TMap<FName, FEaseCurveToolEntry> ToolEntries;
};

} // namespace UE::EaseCurveTool

#undef UE_API
