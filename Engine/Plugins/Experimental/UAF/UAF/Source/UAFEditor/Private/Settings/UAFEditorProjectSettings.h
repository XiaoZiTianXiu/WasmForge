// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "StructUtils/PropertyBag.h"
#include "UAFEditorProjectSettings.generated.h"

/**
 * A lossy coercion (source -> target value type) whose warning should be suppressed in the bindable-value UI.
 * When bidirectional, the reverse coercion (target -> source) is suppressed too.
 */
USTRUCT()
struct FUAFCoercionWarningExclusion
{
	GENERATED_BODY()

	/** The coerced-from (bound source) type. */
	UPROPERTY(EditAnywhere, Category = "Bindable Values")
	EPropertyBagPropertyType SourceType = EPropertyBagPropertyType::None;

	/** The coerced-to (bindable property) type. */
	UPROPERTY(EditAnywhere, Category = "Bindable Values")
	EPropertyBagPropertyType TargetType = EPropertyBagPropertyType::None;

	/** When true, also suppress the reverse coercion (target -> source). */
	UPROPERTY(EditAnywhere, Category = "Bindable Values")
	bool bBidirectional = true;
};

/**
 * UAF Editor Settings that are shared across a project.
 */
UCLASS(MinimalAPI, Config = Editor, defaultconfig)
class UUAFEditorProjectSettings : public UDeveloperSettings
{
	GENERATED_BODY()

	UUAFEditorProjectSettings();

public:
	/** The configuration used the UAF browser for setting up categories */
	UPROPERTY(config, EditAnywhere, DisplayName = "UAF Browser Configuration", Category = UAF, meta = (AllowedClasses = "/Script/UserAssetTagsEditor.TaggedAssetBrowserConfiguration"))
	FSoftObjectPath UAFBrowserCategoryConfiguration;

	/** Additional plugin names to include in the UAF Browser filter bar beyond the auto-discovered project plugins. */
	UPROPERTY(config, EditAnywhere, DisplayName = "Additional Browser Plugin Filters", Category = "UAF Browser Plugin Filters")
	TArray<FName> AdditionalBrowserPluginFilters;

	/** Plugin names to exclude from the auto-discovered project plugin list in the UAF Browser filter bar. */
	UPROPERTY(config, EditAnywhere, DisplayName = "Excluded Browser Plugin Filters", Category = "UAF Browser Plugin Filters")
	TArray<FName> ExcludedBrowserPluginFilters;

	/** Structs added to this list will be displayed in attribute type pickers in UAF abstract skeleton system */
	UPROPERTY(EditAnywhere, config, Category=Default)
	TArray<TSoftObjectPtr<const UScriptStruct>> CustomBoundAttributes;
	
	/** Structs added to this list will be displayed in attribute type pickers in UAF abstract skeleton system */
	UPROPERTY(EditAnywhere, config, Category=Default)
	TArray<TSoftObjectPtr<const UScriptStruct>> CustomUnboundAttributes;

	/** Pairs of coercion types which should not trigger any warning behaviour. Defaults to float<->double. */
	UPROPERTY(EditAnywhere, config, Category = "Bindable Values")
	TArray<FUAFCoercionWarningExclusion> CoercionWarningExclusions;

	/** True if a source->target type coercion's warning is suppressed by CoercionWarningExclusions (bidirectional-aware). */
	bool IsCoercionWarningExcluded(EPropertyBagPropertyType InTargetType, EPropertyBagPropertyType InSourceType) const;
};