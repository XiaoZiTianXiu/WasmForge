// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Validation/DisplayClusterConfigurationValidator.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Kismet2/CompilerResultsLog.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

#include "DisplayClusterConfigurationTypes.h"


bool UDisplayClusterConfigurationValidator::ValidateConfiguration(UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData, FCompilerResultsLog& ValidationResults)
{
	if (!IsValid(DCBlueprint))
	{
		return false;
	}

	if (!IsValid(ConfigData))
	{
		return false;
	}

	// Initialize temporary data
	CompilerSessionResults = &ValidationResults;
	ReportedMissingSubobjectNames.Empty();

	// Release temporary data so we don't waste memory between validation sessions
	ON_SCOPE_EXIT
	{
		CompilerSessionResults = nullptr;
		ReportedMissingSubobjectNames.Empty();
	};

	// Let every validator do its job
	const TArray<UDisplayClusterConfigurationValidator*> Validators = GetValidators(true);
	for (UDisplayClusterConfigurationValidator* Validator : Validators)
	{
		if (!IsValid(Validator))
		{
			continue;
		}

		Validator->Validate(DCBlueprint, ConfigData);
	}

	return true;
}

TArray<UDisplayClusterConfigurationValidator*> UDisplayClusterConfigurationValidator::GetValidators(bool bSorted)
{
	// Get all validator classes
	TArray<UClass*> Classes;
	GetDerivedClasses(UDisplayClusterConfigurationValidator::StaticClass(), Classes);

	// Prepare output container
	TArray<UDisplayClusterConfigurationValidator*> Instances;
	Instances.Reserve(Classes.Num());

	// Instantiate all validators
	for (UClass* Class : Classes)
	{
		if (!IsValid(Class) || Class->HasAnyClassFlags(CLASS_Abstract))
		{
			continue;
		}

		UDisplayClusterConfigurationValidator* Instance = NewObject<UDisplayClusterConfigurationValidator>(GetTransientPackageAsObject(), Class);
		if (!IsValid(Instance))
		{
			continue;
		}

		Instances.Add(Instance);
	}

	// Sort if required
	if (bSorted)
	{
		SortValidators(Instances);
	}

	return Instances;
}

void UDisplayClusterConfigurationValidator::SortValidators(TArray<UDisplayClusterConfigurationValidator*>& InOutValidators)
{
	InOutValidators.Sort(
		[](const UDisplayClusterConfigurationValidator& LHS, const UDisplayClusterConfigurationValidator& RHS)
		{
			const uint8 PrioLHS = static_cast<uint8>(LHS.GetValidationPhase());
			const uint8 PrioRHS = static_cast<uint8>(RHS.GetValidationPhase());

			return PrioLHS < PrioRHS;
		});
}

void UDisplayClusterConfigurationValidator::LogMissingObject(const FName& ObjectName)
{
	// Remember this object name so we don't report it multiple times
	bool bAlreadyExists = false;
	ReportedMissingSubobjectNames.Add(ObjectName, &bAlreadyExists);

	// Add error log
	if (!bAlreadyExists)
	{
		const FText Message = FText::Format(
			NSLOCTEXT("DCCfgValidator", "Result_MissingSubobject", "Found invalid subobject {0}"),
			FText::FromName(ObjectName)
		);

		GetCompilerResults().Error(*Message.ToString());
	}
}
