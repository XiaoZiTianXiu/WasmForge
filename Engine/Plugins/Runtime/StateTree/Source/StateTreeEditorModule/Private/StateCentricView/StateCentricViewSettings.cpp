// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateCentricView/StateCentricViewSettings.h"
#include "StateTreeEditorData.h"
#include "StateTreeViewModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateCentricViewSettings)

// @TODO: Readonly for now to prevent badly cached layouts. Remove readonly once on by default.
bool bEnableStateCentricView = false;
FAutoConsoleVariableRef CVarEnableStateCentricView(
	TEXT("StateTree.Editor.Experimental.EnableStateCentricView"),
	bEnableStateCentricView,
	TEXT("Set true to enable state centric view"),
	ECVF_ReadOnly
);

UStateCentricViewSettings::UStateCentricViewSettings()
{
	PerSchemaSettings.Emplace(UStateTreeSchema::StaticClass(), FStateCentricViewPerSchemaSetting());
}

bool UStateCentricViewSettings::IsStateCentricViewEnabled()
{
	return bEnableStateCentricView;
}

const FStateCentricViewPerSchemaSetting& UStateCentricViewSettings::GetSchemaSettingsDefaultFallback(const FStateTreeViewModel* ViewModel)
{
	if (ViewModel)
	{
		if (const UStateTreeSchema* Schema = ViewModel->GetStateTreeSchema())
		{
			const TSubclassOf<UStateTreeSchema> SchemaClass = Schema->GetClass();
			return UStateCentricViewSettings::GetSchemaSettingsDefaultFallback(SchemaClass);
		}
	}

	return UStateCentricViewSettings::Get().PerSchemaSettings[UStateTreeSchema::StaticClass()];
}

#if WITH_EDITOR

FText UStateCentricViewSettings::GetSectionText() const
{
	return NSLOCTEXT("StateTreeEditor", "StateCentricViewSettingsName", "State Centric View");
}

FText UStateCentricViewSettings::GetSectionDescription() const
{
	return NSLOCTEXT("StateTreeEditor", "StateCentricViewSettingsDescription", "Experimental. Configure options for state centric view.");
}

#endif // WITH_EDITOR

FName UStateCentricViewSettings::GetCategoryName() const
{
	// @TODO: Change me
	return FName(TEXT("Plugins"));
}
