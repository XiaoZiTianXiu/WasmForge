// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "DisplayClusterConfigurationValidator.generated.h"

class FCompilerResultsLog;
class UDisplayClusterBlueprint;
class UDisplayClusterConfigurationData;


/**
 * Base class for nDisplay configuration validators
 * 
 * - Encapsulates the validation process
 * - Provides basic API for any new validators
 */
UCLASS(Abstract)
class DISPLAYCLUSTERCONFIGURATOR_API UDisplayClusterConfigurationValidator
	: public UObject
{
	GENERATED_BODY()

public:

	/**
	 * Validation phase
	 */
	enum class EValidationPhase : uint8
	{
		PreDeafult  = 0, // Run first
		Default     = 1, // Run second
		PostDeafult = 2, // Run last
	};

public:

	/**
	 * Validation entry point. This is the only method used by the nDisplay blueprint compiler
	 * to trigger the validation process.
	 *
	 * @param DCBlueprint       The nDisplay configuration blueprint
	 * @param ConfigData        Configuration data associated with the blueprint instance
	 * @param ValidationResults Compiler results collector
	 * @return True if validation completes successfully
	 */
	static bool ValidateConfiguration(UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData, FCompilerResultsLog& ValidationResults);

	/**
	 * Instantiates and returns all available validators
	 *
	 * @param bSorted Whether the validators should be sorted by validation phase
	 * @return Validator instances
	 */
	static TArray<UDisplayClusterConfigurationValidator*> GetValidators(bool bSorted = true);

	/**
	 * Sorts validator instances
	 *
	 * @param InOutValidators A list of validators to sort
	 */
	static void SortValidators(TArray<UDisplayClusterConfigurationValidator*>& InOutValidators);

public:

	/**
	 * Returns validation phase of a validator instance
	 *
	 * @return Validation phase
	 */
	virtual EValidationPhase GetValidationPhase() const
		PURE_VIRTUAL(UDisplayClusterConfigurationValidator::GetValidationPhase, return EValidationPhase::Default; );

	/**
	 * Returns validator name
	 *
	 * @return Validator name
	 */
	virtual FText GetValidatorName() const
		PURE_VIRTUAL(UDisplayClusterConfigurationValidator::GetValidatorName, return FText::GetEmpty(); );

	/**
	 * Performs validation
	 *
	 * @param DCBlueprint The nDisplay configuration blueprint
	 * @param ConfigData  Configuration data associated with the blueprint instance
	 */
	virtual void Validate(const UDisplayClusterBlueprint* DCBlueprint, const UDisplayClusterConfigurationData* ConfigData)
		PURE_VIRTUAL( UDisplayClusterConfigurationValidator::Validate, );

protected:

	/**
	 * Internal API to report missing subobjects. Those will be error-logged.
	 *
	 * @param ObjectName The name of the missing subobject
	 */
	void LogMissingObject(const FName& ObjectName);

protected:

	/**
	 * Internal API to provide the compiler results collector
	 *
	 * @return Compiler results
	 */
	static FCompilerResultsLog& GetCompilerResults()
	{
		// This should never be called outside of the validation session,
		// therefore this pointer should never be nullptr.
		check(CompilerSessionResults);
		return *CompilerSessionResults;
	}

private:

	/** Keeps actual compiler results collector instance during validation */
	inline static FCompilerResultsLog* CompilerSessionResults = nullptr;

	/** Stores the names of missing subobjects that have been reported */
	inline static TSet<FName> ReportedMissingSubobjectNames;
};
