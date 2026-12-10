// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextVariableSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextVariableSettings)

UAnimNextVariableSettings::UAnimNextVariableSettings()
{
}

const FAnimNextParamType& UAnimNextVariableSettings::GetLastVariableType() const
{
	return LastVariableType;
}

void UAnimNextVariableSettings::SetLastVariableType(const FAnimNextParamType& InLastVariableType)
{
	LastVariableType = InLastVariableType;
}

FName UAnimNextVariableSettings::GetLastVariableName() const
{
	return LastVariableName;
}

void UAnimNextVariableSettings::SetLastVariableName(FName InLastVariableName)
{
	LastVariableName = InLastVariableName;
}

SPinTypeSelector::ESelectorType UAnimNextVariableSettings::GetVariablesViewDefaultPinSelectorType() const
{
	return static_cast<SPinTypeSelector::ESelectorType>(VariablesViewPinSelectorType);
}

void UAnimNextVariableSettings::SetVariablesViewDefaultPinSelectorType(SPinTypeSelector::ESelectorType InLastSelectorType)
{
	VariablesViewPinSelectorType = static_cast<uint32>(InLastSelectorType);
	SaveConfig();
}
