// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DisplayClusterConfigurationTypes_Enums.h"
#include "Render/Upscaler/DisplayClusterUpscalerSettings.h"

#include "StructUtils/PropertyBag.h"

#include "DisplayClusterConfigurationTypes_Upscaler.generated.h"

/**
* Upscaler settings.
* 
* MethodName  - refers to one of the available methods
* EditingData - Editable data for selected Method.
*               FInstancedPropertyBag is an abstract container and is not handled on the nDisplay side.
* 
* MethodName is customized as a drop-down list where items are taken from:
* - EDisplayClusterConfigurationUpscalingMethod enum elements
* - Upscalers exposed in the IUpscalerModularFeature interface.
* 
* EditingData is rebuilt by RefreshEditingData() for a new MethodName, both in the details panel and in the owner's
* PostEditChange (as script edits of MethodName or of the whole struct report it).
* The initial structure FInstancedPropertyBag is derived by the IUpscalerModularFeature::GetSettings().
*/
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfigurationUpscalerSettings
{
	GENERATED_BODY()

public:
	/** Get upscaler settings. */
	bool GetUpscalerSettings(
		const FDisplayClusterConfigurationUpscalerSettings* InDefaultUpscalerSettings,
		FDisplayClusterUpscalerSettings& OutUpscalerSettings) const;

	/**
	 * Calls Visitor for each name that MethodName accepts, in the order the details panel lists them: the built-in
	 * anti-aliasing methods (EDisplayClusterConfigurationUpscalingMethod names), then each registered upscaler. While
	 * nDisplay.render.upscaling.HideDisabledMethods is set (the default), disabled upscalers are skipped.
	 */
	static void ForEachUpscalingMethod(TFunctionRef<void(const FName& InName, const FText& InDisplayName, const FText& InTooltip)> Visitor);

	/** The default settings of the registered upscaler named InMethodName; an empty bag for the built-in methods and unknown names. */
	static FInstancedPropertyBag GetDefaultMethodSettings(const FName& InMethodName);

	/** Whether InMethodName is listed by ForEachUpscalingMethod. */
	static bool IsKnownMethod(const FName& InMethodName);

	/**
	 * Makes InOutEditingData the settings of InMethodName: an empty bag for the built-in methods, the upscaler's settings
	 * otherwise. With bResetValues, the values become the method's defaults; without it, a bag that already has the
	 * method's properties keeps its values, and any other bag is replaced with the defaults. A method that isn't
	 * available (not listed by ForEachUpscalingMethod) leaves the bag unchanged. Returns whether InOutEditingData changed.
	 */
	static bool RefreshEditingData(const FName& InMethodName, FInstancedPropertyBag& InOutEditingData, bool bResetValues);

	/** RefreshEditingData for this MethodName and EditingData, keeping values that still apply. Owners call it from PostEditChange. */
	bool RefreshEditingData(bool bResetValues = false)
	{
		return RefreshEditingData(MethodName, EditingData, bResetValues);
	}

public:
	/** Override the Upscaling method. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Upscaler", meta = (DisplayName = "Upscaling Method"))
	FName MethodName;

	/** Upscaling method settings. */
	UPROPERTY(EditAnywhere, Category = "Upscaler", meta = (DisplayName = "Upscaling Settings"))
	FInstancedPropertyBag EditingData;

	/**
	 * In cases where these upscaler settings are overriding global upscaler settings, this list stores the IDs of the properties
	 * that will override the global settings. These are exposed and utilized when the owner of the UpscalerSettings struct uses
	 * the WithOverrides metadata specifier
	 */
	UPROPERTY()
	TArray<FGuid> ParameterOverrideGuids;
};
