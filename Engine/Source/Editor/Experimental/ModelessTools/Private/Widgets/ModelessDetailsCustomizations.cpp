// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/ModelessDetailsCustomizations.h"

#include "UObject/Object.h"
#include "UObject/UnrealType.h"

using namespace UE::ModelessTools;

FModelessDetailsCustomizations* FModelessDetailsCustomizations::Instance = nullptr;
TMap<FName, TMap<FName, FModelessCustomizationData>> FModelessDetailsCustomizations::Customizations;
TMap<FName, TMap<FName, FModelessEditConditionData>> FModelessDetailsCustomizations::EditConditions;

FModelessDetailsCustomizations* FModelessDetailsCustomizations::Get()
{
	if (!Instance)
	{
		Instance = new FModelessDetailsCustomizations();
	}
	return Instance;
}

void FModelessDetailsCustomizations::RegisterCustomization(const FName& PropertySetName, TSharedRef<IModelessPropertyCustomization> InProvider)
{
	// Key on the plain (number-stripped) name so store and lookup agree; the
	// lookup side (GetCustomizedWidgets / GetEditConditionData) normalizes the
	// same way. Customizations are per-property-set-type, so the FName number
	// component is never part of the identity.
	const FName Key(PropertySetName.GetPlainNameString());
	Customizations.Add(Key, InProvider->GetCustomizationData());
	EditConditions.Add(Key, InProvider->GetEditConditionData());
}

const TMap<FName, FModelessCustomizationData>* FModelessDetailsCustomizations::GetCustomizedWidgets(const FName& PropertySetName)
{
	return Customizations.Find(FName(PropertySetName.GetPlainNameString()));
}

const FModelessCustomizationData* FModelessDetailsCustomizations::GetCustomizationData(const UObject* PropOwner, const FProperty* Property)
{
	if (!PropOwner || !Property)
	{
		return nullptr;
	}
	const TMap<FName, FModelessCustomizationData>* WidgetMap = GetCustomizedWidgets(PropOwner->GetFName());
	if (!WidgetMap)
	{
		return nullptr;
	}
	return WidgetMap->Find(Property->GetFName());
}

const TMap<FName, FModelessEditConditionData>* FModelessDetailsCustomizations::GetEditConditionData(const FName& PropertySetName)
{
	return EditConditions.Find(FName(PropertySetName.GetPlainNameString()));
}

const FModelessEditConditionData* FModelessDetailsCustomizations::GetEditCondition(const UObject* PropOwner, const FProperty* Property)
{
	if (!PropOwner || !Property)
	{
		return nullptr;
	}
	const TMap<FName, FModelessEditConditionData>* EditMap = GetEditConditionData(PropOwner->GetFName());
	if (!EditMap)
	{
		return nullptr;
	}
	return EditMap->Find(Property->GetFName());
}
