// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "SequencerSimpleViewSettings.generated.h"

UENUM()
enum class ESimpleViewTabWellRestoreState : uint8
{
	/** No full view tab well state is waiting to be restored. */
	Unset,
	/** Restore the full view tab well as visible when leaving simple view. */
	Visible,
	/** Restore the full view tab well as hidden when leaving simple view. */
	Hidden
};

UCLASS(MinimalAPI, config=EditorPerProjectUserSettings, DefaultConfig)
class USequencerSimpleViewSettings : public UDeveloperSettings
{
public:
	GENERATED_BODY()

	/** @return True if a full view tab well state is waiting to be restored */
	bool HasFullViewTabWellRestore() const;

	/** @return Tab well hidden state to restore when returning to full Sequencer */
	bool GetFullViewTabWellRestoreHidden() const;

	/** Save the full view tab well hidden state before switching to simple view */
	void SetFullViewTabWellRestore(const bool bInHidden);

	/** Clear the full view tab well state after it has been restored */
	void ClearFullViewTabWellRestore();

	/** @return True if the Sequencer tab well should be hidden when entering simple view */
	bool IsTabWellHidden() const;

	/** Save the tab well hidden state to use when entering simple view */
	void SetTabWellHidden(const bool bInHidden);

	/** Show the toolbar above the timeline */
	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (DisplayName = "ToolBar"))
	bool bShowToolBar = true;

	/** Show the transport controls under the timeline */
	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (DisplayName = "Transport Controls"))
	bool bShowTransportControls = true;

	/** Show the range controls under the timeline */
	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (DisplayName = "Range Controls"))
	bool bShowRangeControls = true;

private:
	/** Hidden persisted tab well state to use when entering simple view */
	UPROPERTY(Config)
	bool bSimpleViewTabWellHidden = true;

	/** Hidden persisted full view tab well state captured before entering simple view */
	UPROPERTY(Config)
	ESimpleViewTabWellRestoreState FullViewTabWellRestoreState = ESimpleViewTabWellRestoreState::Unset;
};
