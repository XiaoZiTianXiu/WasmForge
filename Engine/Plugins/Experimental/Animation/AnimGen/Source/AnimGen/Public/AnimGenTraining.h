// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "Misc/Timespan.h"

#include "AnimGenTraining.generated.h"

#define UE_API ANIMGEN_API

/** Enumeration of the training devices. */
UENUM(BlueprintType, Category = "AnimGen")
enum class EAnimGenTrainingDevice : uint8
{
	CPU,
	GPU,
};

/** Enumeration of activation functions. */
UENUM(BlueprintType, Category = "AnimGen")
enum class EAnimGenActivationFunction : uint8
{
	/** ELU Activation - Generally performs better than ReLU and is not prone to gradient collapse but slower to evaluate. */
	ELU		UMETA(DisplayName = "ELU"),

	/** ReLU Activation - Fast to train and evaluate but occasionally causes gradient collapse and untrainable networks. */
	ReLU	UMETA(DisplayName = "ReLU"),

	/** TanH Activation - Smooth activation function that is slower to train and evaluate but sometimes more stable for certain tasks. */
	TanH	UMETA(DisplayName = "TanH"),

	/** GELU Activation - Similar to ELU but sometimes can perform better for deeper networks. */
	GELU	UMETA(DisplayName = "GELU"),
};

/** Enumeration of different weight initialization. */
UENUM(BlueprintType, Category = "AnimGen")
enum class EAnimGenWeightInit : uint8
{
	Gaussian = 0,
	Uniform = 1
};

/** Enumeration of the status of a training process. */
UENUM(BlueprintType, Category = "AnimGen")
enum class EAnimGenTrainingStatus : uint8
{
	NotStarted = 0,
	Preparing = 1,
	Training = 2,
	Done = 3,
};

/**
 * Base class for the editor-only objects which own the training process of an AnimGen asset.
 *
 * Trainers live on the asset itself rather than on the asset editor, so training can be started, stopped and queried from Blueprint or
 * Python, and keeps running if the asset editor is closed. A trainer may run several training processes in sequence (e.g. training and
 * then distillation), each of which reports its own progress and is referred to by index.
 */
UCLASS(MinimalAPI, Abstract, BlueprintType)
class UAnimGenTrainer : public UObject
{
	GENERATED_BODY()

public:

	/** These objects only exist as editor-only default subobjects, so they must be stripped when cooking */
	virtual bool IsEditorOnly() const override { return true; }

	/** Make sure the training subprocess is shut down if the asset is destroyed while training */
	virtual void BeginDestroy() override
	{
#if WITH_EDITOR
		if (IsTraining()) { StopTraining(); }
#endif
		Super::BeginDestroy();
	}

#if WITH_EDITOR

public:

	/** Prepares the training data and launches the training subprocess. Does nothing if training is already running. */
	UFUNCTION(BlueprintCallable, Category = "AnimGen|Training")
	virtual void StartTraining() {}

	/** Stops the training subprocess if it is running */
	UFUNCTION(BlueprintCallable, Category = "AnimGen|Training")
	virtual void StopTraining() {}

	/** Checks if training is currently running */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual bool IsTraining() const { return false; }

	/** Gets the error message from the last attempt to start training. Empty if there was no error. */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual FText GetErrorMessage() const { return FText(); }

public:

	/** Gets the number of training processes this trainer runs */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual int32 GetTrainingProcessNum() const { return 1; }

	/** Gets the display name of the given training process */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual FText GetTrainingProcessName(const int32 ProcessIdx = 0) const { return NSLOCTEXT("AnimGenTraining", "TrainingProcess", "Training"); }

	/** Gets the status of the given training process */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual EAnimGenTrainingStatus GetTrainingStatus(const int32 ProcessIdx = 0) const { return EAnimGenTrainingStatus::NotStarted; }

	/** Gets the current iteration of the given training process */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual int32 GetIteration(const int32 ProcessIdx = 0) const { return 0; }

	/** Gets the total number of iterations the given training process will run for */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual int32 GetMaxIterations(const int32 ProcessIdx = 0) const { return 0; }

	/** Gets the most recent training loss reported by the given training process */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual float GetTrainingLoss(const int32 ProcessIdx = 0) const { return 0.0f; }

	/**
	 * Gets an estimate of the time remaining for the given training process. Returns false if no estimate is available yet, which is the case
	 * until the process has run for some number of iterations.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen|Training")
	virtual bool GetEstimatedTimeRemaining(FTimespan& OutTimeRemaining, const int32 ProcessIdx = 0) const { OutTimeRemaining = FTimespan::Zero(); return false; }

public:

	/** Broadcast once the training data has been prepared and written to the asset, just before the training subprocess is launched */
	FSimpleMulticastDelegate OnTrainingStarted;

protected:

	/**
	 * Checks if the asset which owns this trainer has been deleted or is being destroyed. Deleting an asset only marks it as garbage, and it may
	 * be some time before it is actually collected, so trainers check this while polling to stop training as soon as the asset is deleted.
	 */
	bool IsOwnerDeleted() const
	{
		const UObject* Owner = GetOuter();
		return !::IsValid(Owner) || Owner->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed);
	}

#endif
};

#undef UE_API
