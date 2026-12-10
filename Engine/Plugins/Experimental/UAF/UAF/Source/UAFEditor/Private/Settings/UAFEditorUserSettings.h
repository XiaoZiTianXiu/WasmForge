// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "Styling/SlateColor.h"
#include "UAFEditorUserSettings.generated.h"

struct FAnimNextParamType;

/**
 * UAF Editor Settings that are unique per user.
 */
UCLASS(MinimalAPI, Config = EditorPerProjectUserSettings, meta = (DisplayName = "UAF Editor User Settings"))
class UUAFEditorUserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

	UUAFEditorUserSettings();

public:

	/** True if the UAF Browser hotkey opens the sidebar (Right), false will open status bar (Bottom) */
	UPROPERTY(EditAnywhere, Category="UAF", Config)
	bool bSummonUAFBrowserHotkeyOpensSidebar = true;
	
	/** If true, functions in UAF workspaces will open in a separate tab per default */
	UPROPERTY(EditAnywhere, Category="UAF", Config)
	bool bAutoOpenFunctionsInSeparateTabs = true;

	/** If true, double-clicking a UAF Find result opens the target in its own document tab, focusing that tab if it is already open; if false, the target opens in the currently active tab, replacing its contents. */
	UPROPERTY(EditAnywhere, Category="UAF", Config)
	bool bAutoOpenFindResultsInSeparateTabs = true;

	/** If true, when user starts PIE any UAF assets requiring compilation will automatically be compiled */
	UPROPERTY(EditAnywhere, Category="UAF", Config)
	bool bAutoCompileOutOfDateAssets = true;

	/** If true, shows the GUIDs of variables and functions in the bindable-value picker popup. */
	UPROPERTY(EditAnywhere, Category="UAF|Bindable Values", Config)
	bool bShowBindingGuids = false;

	/** If true, the bindable-value lozenge marks local (same-asset) bindings instead of shared/cross-asset ones. */
	UPROPERTY(EditAnywhere, Category="UAF|Bindable Values", Config)
	bool bMarkLocalBindings = false;

	/** If true, the bindable-value coercion glyph is coloured by the coerced-from (source) type's pin colour. */
	UPROPERTY(EditAnywhere, Category="UAF|Bindable Values", Config)
	bool bColorCoercionBySourceType = true;

	/** Coercion-glyph colour for a coerced-from source type: its pin colour when bColorCoercionBySourceType is on, else foreground. */
	FSlateColor GetCoercionGlyphColor(const FAnimNextParamType& InSourceType) const;

	/** Default columns to hide in the UAF Browser asset list. Applies to all browser instances (docked, sidebar, drawer). */
	UPROPERTY(EditAnywhere, Category="UAF|Browser", Config)
	TArray<FString> UAFBrowserHiddenColumns;

	/** Broadcasts to synchronize column visibility across all browser instances. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnBrowserHiddenColumnsChanged, const TArray<FString>& /*HiddenColumnIds*/);
	FOnBrowserHiddenColumnsChanged OnBrowserHiddenColumnsChanged;
};
