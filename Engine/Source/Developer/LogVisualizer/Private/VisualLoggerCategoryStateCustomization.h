// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Internationalization/Text.h"
#include "IPropertyTypeCustomization.h"
#include "Logging/LogVerbosity.h"
#include "Templates/SharedPointerFwd.h"
#include "Types/SlateEnums.h"
#include "UObject/NameTypes.h"

class IPropertyHandle;

/**
 * Per-side configuration for FVisualLoggerCategoryStateCustomization.
 *
 * Captures the small set of differences between the display-state and recording-state structs:
 *   - The three UPROPERTY identifiers on the struct (looked up via GET_MEMBER_NAME_CHECKED at factory time, never with raw strings).
 *   - The left-column label ("Render" vs "Record") and the three tooltips.
 *
 * Everything else (layout shape, cell widths, verbosity dropdown contents, getter/setter wiring) is shared by the customization itself.
 */
struct FCategoryStateLayoutConfig
{
	FName ShouldFieldName;
	FName VerbosityFieldName;
	FName LabelFieldName;

	FText LeftColumnLabel;
	FText ShouldTooltip;
	FText LabelTooltip;
	FText VerbosityTooltip;
};

/**
 * Detail-panel customization for FVisualLoggerCategoryDisplayState and FVisualLoggerCategoryRecordingState.
 *
 * The two structs are deliberate mirrors of each other on the render and recording sides; rather than duplicate two near-identical customizations
 * we register the SAME class twice (once via MakeDisplayInstance, once via MakeRecordingInstance) with a per-side FCategoryStateLayoutConfig.
 *
 * Single-row layout per TMap entry:
 *
 *     Name | "Render"/"Record" [checkbox] | "Label" [checkbox] | Verbosity [combo]
 *
 * The raw uint8 spin-box the engine would otherwise generate for the verbosity field (it is uint8 because ELogVerbosity::Type is a non-reflected
 * C++ enum) is replaced with an SComboBox of named verbosity entries (NoLogging .. VeryVerbose).
 * The two bool fields keep their default checkbox rendering inside fixed-width cells so columns align across rows in the TMap view.
 *
 * Registered in FLogVisualizerModule::StartupModule via FPropertyEditorModule::RegisterCustomPropertyTypeLayout, scoped to "VisualLoggerCategoryDisplayState" and "VisualLoggerCategoryRecordingState".
 */
class FVisualLoggerCategoryStateCustomization : public IPropertyTypeCustomization
{
public:
	explicit FVisualLoggerCategoryStateCustomization(FCategoryStateLayoutConfig InConfig);

	static TSharedRef<IPropertyTypeCustomization> MakeDisplayInstance();
	static TSharedRef<IPropertyTypeCustomization> MakeRecordingInstance();

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, class FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, class IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

private:
	/** Read the uint8-typed verbosity handle and project to ELogVerbosity::Type for combobox state. */
	ELogVerbosity::Type GetCurrentVerbosity() const;

	/** Write ELogVerbosity::Type back through the uint8-typed property handle, going through the property system so undo/redo and PostEditChangeProperty fire. */
	void SetCurrentVerbosity(ELogVerbosity::Type Verbosity);

	/** Combobox selection callback; forwards to SetCurrentVerbosity when a valid option is picked. */
	void OnVerbositySelectionChanged(TSharedPtr<ELogVerbosity::Type> NewSelection, ESelectInfo::Type SelectInfo);

	FCategoryStateLayoutConfig Config;
	TSharedPtr<IPropertyHandle> VerbosityHandle;
	TArray<TSharedPtr<ELogVerbosity::Type>> VerbosityOptions;
};
