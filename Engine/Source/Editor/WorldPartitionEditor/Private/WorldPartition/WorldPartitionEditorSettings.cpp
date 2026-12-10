// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/WorldPartitionEditorSettings.h"
#include "WorldPartition/WorldPartition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WorldPartitionEditorSettings)

PRAGMA_DISABLE_DEPRECATION_WARNINGS

namespace UE::WorldPartitionEditorSettings::Private
{
	// Applies the property's ClampMin, which the settings window enforces, so code and scripts get the same limit
	int32 ClampToPropertyMin(FName PropertyName, int32 Value)
	{
		static const FName ClampMinName(TEXT("ClampMin"));
		const FProperty* Property = UWorldPartitionEditorSettings::StaticClass()->FindPropertyByName(PropertyName);
		if (Property && Property->HasMetaData(ClampMinName))
		{
			return FMath::Max(Value, Property->GetIntMetaData(ClampMinName));
		}
		return Value;
	}
}

UWorldPartitionEditorSettings::UWorldPartitionEditorSettings()
{
	CommandletClass = UWorldPartitionConvertCommandlet::StaticClass();
	InstancedFoliageGridSize = 25600;
	MinimapLowQualityWorldUnitsPerPixelThreshold = 12800;
	bEnableLoadingInEditor = true;
	bEnableStreamingGenerationLogOnPIE = false;
	bShowHLODsInEditor = true;
	bShowHLODsOverLoadedRegions = false;
	HLODMinDrawDistance = 0;
	HLODMaxDrawDistance = 0;
	bDisablePIE = false;
	bDisableBugIt = false;
	bAdvancedMode = true;
	bEnableAdvancedHLODSettings = true;
}

UWorldPartitionEditorSettings::FOnWorldPartitionEditorSettingsChanged& UWorldPartitionEditorSettings::OnSettingsChanged()
{
	return GetMutableDefault<UWorldPartitionEditorSettings>()->SettingsChangedDelegate;
}

FName UWorldPartitionEditorSettings::GetEnableLoadingInEditorPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableLoadingInEditor);
}

FName UWorldPartitionEditorSettings::GetEnableAdvancedHLODSettingsPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableAdvancedHLODSettings);
}

TSubclassOf<UWorldPartitionConvertCommandlet> UWorldPartitionEditorSettings::GetCommandletClass() const
{
	return CommandletClass;
}

void UWorldPartitionEditorSettings::SetCommandletClass(const TSubclassOf<UWorldPartitionConvertCommandlet>& InCommandletClass)
{
	if (CommandletClass != InCommandletClass)
	{
		CommandletClass = InCommandletClass;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, CommandletClass));
	}
}

int32 UWorldPartitionEditorSettings::GetInstancedFoliageGridSize() const
{
	return InstancedFoliageGridSize;
}

void UWorldPartitionEditorSettings::SetInstancedFoliageGridSize(int32 InInstancedFoliageGridSize)
{
	const int32 NewInstancedFoliageGridSize = UE::WorldPartitionEditorSettings::Private::ClampToPropertyMin(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, InstancedFoliageGridSize), InInstancedFoliageGridSize);
	if (InstancedFoliageGridSize != NewInstancedFoliageGridSize)
	{
		InstancedFoliageGridSize = NewInstancedFoliageGridSize;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, InstancedFoliageGridSize));
	}
}

int32 UWorldPartitionEditorSettings::GetMinimapLowQualityWorldUnitsPerPixelThreshold() const
{
	return MinimapLowQualityWorldUnitsPerPixelThreshold;
}

void UWorldPartitionEditorSettings::SetMinimapLowQualityWorldUnitsPerPixelThreshold(int32 InMinimapLowQualityWorldUnitsPerPixelThreshold)
{
	const int32 NewThreshold = UE::WorldPartitionEditorSettings::Private::ClampToPropertyMin(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, MinimapLowQualityWorldUnitsPerPixelThreshold), InMinimapLowQualityWorldUnitsPerPixelThreshold);
	if (MinimapLowQualityWorldUnitsPerPixelThreshold != NewThreshold)
	{
		MinimapLowQualityWorldUnitsPerPixelThreshold = NewThreshold;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, MinimapLowQualityWorldUnitsPerPixelThreshold));
	}
}

bool UWorldPartitionEditorSettings::GetEnableLoadingInEditor() const
{
	return bEnableLoadingInEditor;
}

void UWorldPartitionEditorSettings::SetEnableLoadingInEditor(bool bInEnableLoadingInEditor)
{
	if (bEnableLoadingInEditor != bInEnableLoadingInEditor)
	{
		bEnableLoadingInEditor = bInEnableLoadingInEditor;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableLoadingInEditor));
	}
}

void UWorldPartitionEditorSettings::SetEnableLoadingInEditorWithoutSaving(bool bInEnableLoadingInEditor)
{
	if (bEnableLoadingInEditor != bInEnableLoadingInEditor)
	{
		bEnableLoadingInEditor = bInEnableLoadingInEditor;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableLoadingInEditor), /*bSaveConfig*/ false);
	}
}

bool UWorldPartitionEditorSettings::GetEnableStreamingGenerationLogOnPIE() const
{
	return bEnableStreamingGenerationLogOnPIE;
}

void UWorldPartitionEditorSettings::SetEnableStreamingGenerationLogOnPIE(bool bInEnableStreamingGenerationLogOnPIE)
{
	if (bEnableStreamingGenerationLogOnPIE != bInEnableStreamingGenerationLogOnPIE)
	{
		bEnableStreamingGenerationLogOnPIE = bInEnableStreamingGenerationLogOnPIE;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableStreamingGenerationLogOnPIE));
	}
}

bool UWorldPartitionEditorSettings::GetShowHLODsInEditor() const
{
	return bShowHLODsInEditor;
}

void UWorldPartitionEditorSettings::SetShowHLODsInEditor(bool bInShowHLODsInEditor)
{
	if (bShowHLODsInEditor != bInShowHLODsInEditor)
	{
		bShowHLODsInEditor = bInShowHLODsInEditor;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bShowHLODsInEditor));
	}
}

bool UWorldPartitionEditorSettings::GetShowHLODsOverLoadedRegions() const
{
	return bShowHLODsOverLoadedRegions;
}

void UWorldPartitionEditorSettings::SetShowHLODsOverLoadedRegions(bool bInShowHLODsOverLoadedRegions)
{
	if (bShowHLODsOverLoadedRegions != bInShowHLODsOverLoadedRegions)
	{
		bShowHLODsOverLoadedRegions = bInShowHLODsOverLoadedRegions;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bShowHLODsOverLoadedRegions));
	}
}

bool UWorldPartitionEditorSettings::GetEnableAdvancedHLODSettings() const
{
	return bEnableAdvancedHLODSettings;
}

void UWorldPartitionEditorSettings::SetEnableAdvancedHLODSettings(bool bInEnableAdvancedHLODSettings)
{
	if (bEnableAdvancedHLODSettings != bInEnableAdvancedHLODSettings)
	{
		bEnableAdvancedHLODSettings = bInEnableAdvancedHLODSettings;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableAdvancedHLODSettings));
	}
}

void UWorldPartitionEditorSettings::SetEnableAdvancedHLODSettingsWithoutSaving(bool bInEnableAdvancedHLODSettings)
{
	if (bEnableAdvancedHLODSettings != bInEnableAdvancedHLODSettings)
	{
		bEnableAdvancedHLODSettings = bInEnableAdvancedHLODSettings;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableAdvancedHLODSettings), /*bSaveConfig*/ false);
	}
}

double UWorldPartitionEditorSettings::GetHLODMinDrawDistance() const
{
	return HLODMinDrawDistance;
}

void UWorldPartitionEditorSettings::SetHLODMinDrawDistance(double InHLODMinDrawDistance)
{
	if (HLODMinDrawDistance != InHLODMinDrawDistance)
	{
		HLODMinDrawDistance = InHLODMinDrawDistance;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, HLODMinDrawDistance));
	}
}

double UWorldPartitionEditorSettings::GetHLODMaxDrawDistance() const
{
	return HLODMaxDrawDistance;
}

void UWorldPartitionEditorSettings::SetHLODMaxDrawDistance(double InHLODMaxDrawDistance)
{
	if (HLODMaxDrawDistance != InHLODMaxDrawDistance)
	{
		HLODMaxDrawDistance = InHLODMaxDrawDistance;
		TriggerPropertyChangeEvent(GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, HLODMaxDrawDistance));
	}
}

bool UWorldPartitionEditorSettings::GetDisableBugIt() const
{
	return bDisableBugIt;
}

void UWorldPartitionEditorSettings::SetDisableBugIt(bool bInDisableBugIt)
{
	bDisableBugIt = bInDisableBugIt;
}

bool UWorldPartitionEditorSettings::GetDisablePIE() const
{
	return bDisablePIE;
}

void UWorldPartitionEditorSettings::SetDisablePIE(bool bInDisablePIE)
{
	bDisablePIE = bInDisablePIE;
}

bool UWorldPartitionEditorSettings::GetAdvancedMode() const
{
	return bAdvancedMode;
}

void UWorldPartitionEditorSettings::SetAdvancedMode(bool bInAdvancedMode)
{
	bAdvancedMode = bInAdvancedMode;
}

void UWorldPartitionEditorSettings::TriggerPropertyChangeEvent(FName PropertyName, bool bSaveConfig)
{
	// Saved like an edit in the settings window, so a change made from code or scripts persists. Only this property is
	// saved: SaveConfig() would also write session overrides of other properties, such as UEFN's (see the WithoutSaving setters)
	if (bSaveConfig)
	{
		FSaveConfigContext Context;
		Context.PropertyNames = { PropertyName };
		SaveConfig(Context);
	}

	FPropertyChangedEvent PCE(GetClass()->FindPropertyByName(PropertyName), EPropertyChangeType::ValueSet);
	PostEditChangeProperty(PCE);
}

void UWorldPartitionEditorSettings::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.Property)
	{
		if (PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UWorldPartitionEditorSettings, bEnableLoadingInEditor))
		{
			if (UWorldPartition* WorldPartition = GWorld ? GWorld->GetWorldPartition() : nullptr)
			{
				WorldPartition->OnEnableLoadingInEditorChanged();
			}
		}

		SettingsChangedDelegate.Broadcast(PropertyChangedEvent.Property->GetFName(), *this);
	}	
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS
