// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "UnrealCanvasVersionManager.h"

template<typename OptionType> class SComboBox;

DECLARE_DELEGATE_OneParam(FOnUnrealCanvasVersionPicked, TSharedPtr<FUnrealCanvasVersionInfo> /*Version*/);

/**
 * Shared factory for the Unreal Canvas version dropdown widget.
 * Used by SUnrealCanvasPanel's toolbar and FUnrealCanvasBridgeSettingsCustomization's settings row.
 *
 * Caller owns the lifetime of OutOptions (passed in so the caller can refresh independently).
 * The returned widget is a TSharedRef<SWidget> so callers can place it in any Slot.
 */
struct FUnrealCanvasVersionDropdown
{
    /** Populate OutOptions from the given list of versions (clears first), followed by
     *  RemoteVersions (FUnrealCanvasVersionManager::GetRemoteVersions: group headers and
     *  "(Download)" entries). */
    static void BuildOptions(
        const TArray<FUnrealCanvasVersionInfo>& Versions,
        TArray<TSharedPtr<FUnrealCanvasVersionInfo>>& OutOptions,
        const TArray<FUnrealCanvasVersionInfo>& RemoteVersions = TArray<FUnrealCanvasVersionInfo>());

    /** Ask before a picked "(Download)" entry is fetched. True to go ahead. */
    static bool ConfirmRemoteDownload(const FUnrealCanvasVersionInfo& Version);

    /**
     * Create the combo widget. The closed-combo content shows the currently-selected
     * version's display text, falling back to PlaceholderLabel when nothing is selected.
     *
     * @param Options                  Backing array (owned by the caller).
     * @param OnPicked                 Invoked with the chosen version (ignores Direct selections and group headers).
     *                                 A bIsRemote version is not installed; the handler downloads it.
     * @param PlaceholderLabel         Text shown on the closed combo when no version is selected.
     * @param InitialSelectionFolder   Folder name to pre-select (matched against Options); empty = none.
     * @param OutComboBox              Optional: receives the created SComboBox so the caller can RefreshOptions().
     * @param IsEnabledAttr            Optional: controls whether the combo is interactable.
     */
    static TSharedRef<SWidget> Make(
        TArray<TSharedPtr<FUnrealCanvasVersionInfo>>* Options,
        FOnUnrealCanvasVersionPicked OnPicked,
        const FText& PlaceholderLabel,
        const FString& InitialSelectionFolder = FString(),
        TSharedPtr<SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>>* OutComboBox = nullptr,
        TAttribute<bool> IsEnabledAttr = true);
};
