// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EaseCurveLibrary.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/Object.h"
#include "EaseCurveToolSettings.generated.h"

/** The settings a tool starts at, kept in one place so the settings page default and the default on a
 * saved record cannot drift apart */
namespace EaseCurveToolDefaults
{
	constexpr int32 GraphSize = 140;
	constexpr int32 GridSize = 8;
	constexpr bool bGridSnap = false;
	constexpr bool bAutoZoomToFit = false;
	constexpr bool bAutoFlipTangents = true;
}

/** The settings the tools on one Sequencer type share. Every level sequence reads one record, every
 * Niagara sequence another, and so on, so a tool opened on a sequence for the first time starts where
 * the last tool on that kind of sequence left off. */
USTRUCT()
struct FEaseCurveToolSequencerTypeSettings
{
	GENERATED_BODY()

	/** The extender's id for the Sequencer type, which is the name of the settings object that type uses */
	UPROPERTY()
	FName SequencerTypeId;

	UPROPERTY()
	bool bToolTabVisible = false;

	UPROPERTY()
	int32 GraphSize = EaseCurveToolDefaults::GraphSize;

	UPROPERTY()
	int32 GridSize = EaseCurveToolDefaults::GridSize;

	UPROPERTY()
	bool bGridSnap = EaseCurveToolDefaults::bGridSnap;

	UPROPERTY()
	bool bAutoZoomToFit = EaseCurveToolDefaults::bAutoZoomToFit;

	UPROPERTY()
	bool bAutoFlipTangents = EaseCurveToolDefaults::bAutoFlipTangents;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEaseCurveToolSequencerTypeSettingsChanged, FName /*InSequencerTypeId*/)

UCLASS(config=EditorPerProjectUserSettings, meta = (DisplayName = "Ease Curve Tool"))
class UEaseCurveToolSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEaseCurveToolSettings();

	bool ShouldShowInSidebar() const { return bShowInSidebar; }

	/** @return The saved settings for this Sequencer type, or the defaults if it has none saved */
	FEaseCurveToolSequencerTypeSettings GetSequencerTypeSettings(const FName InSequencerTypeId) const;

	/** Saves the settings for the Sequencer type the record names, replacing what that type had before,
	 * and tells every open tool the record changed */
	void SetSequencerTypeSettings(const FEaseCurveToolSequencerTypeSettings& InTypeSettings);

	/** Event that broadcasts when the settings a Sequencer type shares are saved, so the other tools on
	 * that type can pick up what one of them changed */
	FOnEaseCurveToolSequencerTypeSettingsChanged& OnSequencerTypeSettingsChanged() { return SequencerTypeSettingsChangedDelegate; }

	bool ShouldShowCurveEditorToolbar() const { return bShowCurveEditorToolbarButton; }

	TObjectPtr<UEaseCurveLibrary> GetPresetLibrary() const { return DefaultPresetLibrary.LoadSynchronous(); }
	void SetPresetLibrary(const TObjectPtr<UEaseCurveLibrary>& InWeakPresetLibrary) { DefaultPresetLibrary = InWeakPresetLibrary; }

	FText GetNewPresetCategory() const { return NewPresetCategory; }

	FString GetQuickEaseTangents() const { return QuickEaseTangents; }
	void SetQuickEaseTangents(const FString& InTangents) { QuickEaseTangents = InTangents; }

	int32 GetGraphSize() const { return GraphSize; }

	bool GetGridSnap() const { return bGridSnap; }

	int32 GetGridSize() const { return GridSize; }

	bool GetAutoZoomToFit() const { return bAutoZoomToFit; }

private:
	/** If true, displays the tool in the Sequencer sidebar drawer */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	bool bShowInSidebar = true;

	/** If true, shows the ease curve combo button in the curve editor toolbar */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	bool bShowCurveEditorToolbarButton = false;

	/** The settings each Sequencer type was left with, one record per Sequencer type */
	UPROPERTY(Config)
	TArray<FEaseCurveToolSequencerTypeSettings> SequencerTypeSettings;

	FOnEaseCurveToolSequencerTypeSettingsChanged SequencerTypeSettingsChangedDelegate;

	/** The preset library to use by default and saved when a preset library is changed from a dropdown */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	TSoftObjectPtr<UEaseCurveLibrary> DefaultPresetLibrary;

	/** The name of the category to place newly created curve presets. */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	FText NewPresetCategory;

	/** The tangents to apply for quick ease. Should be in the format of four comma-separated cubic bezier points. Ex. "0.45, 0.34, 0.0, 1.00" */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	FString QuickEaseTangents;

	/** The height a tool starts at while its Sequencer type has nothing saved. Tools on the same
	 * Sequencer type share the height from then on. */
	UPROPERTY(Config, EditAnywhere, Category = "Graph Editor", meta = (UIMin = 64, ClampMin = 64, UIMax = 256, ClampMax = 256, Delta = 1))
	int32 GraphSize = EaseCurveToolDefaults::GraphSize;

	/** If true, a tool starts out snapping tangents to the grid while its Sequencer type has nothing
	 * saved. Tools on the same Sequencer type share the setting from then on. */
	UPROPERTY(Config, EditAnywhere, Category = "Graph Editor")
	bool bGridSnap = EaseCurveToolDefaults::bGridSnap;

	/** The grid size a tool starts at while its Sequencer type has nothing saved. Tools on the same
	 * Sequencer type share the size from then on. */
	UPROPERTY(Config, EditAnywhere, Category = "Graph Editor", meta = (UIMin = 4, ClampMin = 4, UIMax = 24, ClampMax = 24, Delta = 1))
	int32 GridSize = EaseCurveToolDefaults::GridSize;

	/** If true, a tool starts out auto zooming the graph editor to fit the tangent handles after they
	 * have been changed, while its Sequencer type has nothing saved. Tools on the same Sequencer type
	 * share the setting from then on. */
	UPROPERTY(Config, EditAnywhere, Category = "Graph Editor")
	bool bAutoZoomToFit = EaseCurveToolDefaults::bAutoZoomToFit;

	/** If true, a tool starts out auto flipping tangents when sequential key frame curve values are
	 * descending, while its Sequencer type has nothing saved. Tools on the same Sequencer type share
	 * the setting from then on. */
	UPROPERTY(Config, EditAnywhere, Category = "Graph Editor")
	bool bAutoFlipTangents = EaseCurveToolDefaults::bAutoFlipTangents;
};
