// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/BlendSpace.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "BlendSpaceController.generated.h"

#define UE_API ANIMATIONBLUEPRINTLIBRARY_API

class UAnimSequence;
class UBlendSpace;
struct FBlendParameter;

/**
 * The Controller is the sole authority to perform changes on a Blend Space's samples and axes. Any mutation made will
 * cause a subsequent notify (EBlendSpaceNotifyType) to be broadcast from the Blend Space's ModifiedEvent, alongside a
 * payload describing the mutation. These notifies should be relied upon to update any dependent views or derived data.
 * Retrieve it with UBlendSpaceScriptingLibrary::GetController (blend_space.get_controller() in Python). A refused
 * operation logs "<Operation>: <RuleId>: <Asset>: <Detail>", raises it as a script error and returns its failure value.
 */
UCLASS(BlueprintType, MinimalAPI)
class UBlendSpaceController : public UObject
{
	GENERATED_BODY()

public:
	/**
	* Returns the controller of the blend space, creating a transient one on first use.
	*
	* @param	InBlendSpace			Blend space to edit
	*
	* @return	The controller, or null for a null blend space, a class default object or an archetype
	*/
	static UE_API UBlendSpaceController* Get(UBlendSpace* InBlendSpace);

	/**
	* @return	The blend space this controller edits
	*/
	UFUNCTION(BlueprintPure, Category = "Blend Space")
	UE_API UBlendSpace* GetBlendSpace() const;

	/**
	* Adds a new sample with the settings of Sample. Broadcasts a EBlendSpaceNotifyType::SampleAdded notify if successful.
	* The sample value has to lie within the axis ranges, and on a grid point when the axis snaps to its grid.
	*
	* @param	Sample					Sample to add, with its animation and settings
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Index of the new sample, or INDEX_NONE if it was refused
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API int32 AddSample(const FBlendSample& Sample, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Adds a new sample playing Animation with default sample settings. Broadcasts a EBlendSpaceNotifyType::SampleAdded notify if successful.
	*
	* @param	Animation				Animation the new sample plays
	* @param	SampleValue				Position of the new sample, see AddSample
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Index of the new sample, or INDEX_NONE if it was refused
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API int32 AddAnimationSample(const UAnimSequence* Animation, FVector SampleValue, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Copies an existing sample to a new sample at another position. Broadcasts a EBlendSpaceNotifyType::SampleAdded notify if successful.
	*
	* @param	SampleIndex				Index of the sample to copy
	* @param	NewSampleValue			Position of the new sample
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Index of the new sample, or INDEX_NONE if it was refused
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API int32 DuplicateSample(int32 SampleIndex, FVector NewSampleValue, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Moves an existing sample to another position. Broadcasts a EBlendSpaceNotifyType::SampleMoved notify if successful.
	*
	* @param	SampleIndex				Index of the sample to move
	* @param	NewSampleValue			New position of the sample
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Whether or not the sample was moved
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API bool MoveSample(int32 SampleIndex, FVector NewSampleValue, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Removes a sample; the last sample takes its index. Broadcasts a EBlendSpaceNotifyType::SampleRemoved notify if successful.
	*
	* @param	SampleIndex				Index of the sample to remove
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Whether or not the sample was removed
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API bool RemoveSample(int32 SampleIndex, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Replaces the animation of a sample. Broadcasts a EBlendSpaceNotifyType::SampleReplaced notify if successful.
	* A single-frame index the new animation does not have is reset to 0.
	*
	* @param	SampleIndex				Index of the sample
	* @param	Animation				Animation the sample plays from now on
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Whether or not the animation was replaced
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API bool ReplaceSampleAnimation(int32 SampleIndex, const UAnimSequence* Animation, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Replaces all settings of an existing sample with those of Sample. Broadcasts a EBlendSpaceNotifyType::SampleUpdated notify if successful.
	*
	* @param	SampleIndex				Index of the sample to update
	* @param	Sample					New settings of the sample
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Whether or not the sample was updated
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API bool UpdateSample(int32 SampleIndex, const FBlendSample& Sample, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Replaces one axis, snapping the samples onto the new range if required. Broadcasts a EBlendSpaceNotifyType::AxisChanged notify if successful.
	*
	* @param	AxisIndex				Index of the axis, 0 to 2
	* @param	Parameter				New settings of the axis
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Whether or not the axis was set
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API bool SetAxisParameter(int32 AxisIndex, const FBlendParameter& Parameter, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Removes all samples, even when the axes are invalid. Broadcasts a EBlendSpaceNotifyType::SampleRemoved notify if successful.
	*
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*
	* @return	Whether or not the samples were cleared; false only without a blend space
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API bool ClearSamples(bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Opens an interaction bracket, used for combining a set of controller actions into one transaction and one rebuild.
	* Broadcasts a EBlendSpaceNotifyType::BracketOpened notify. Every OpenBracket needs its CloseBracket (try/finally in Python):
	* until then Undo does nothing and every other edit in the editor joins the transaction.
	*
	* @param	Description				Description of the bracket, e.g. "Setting up Blend Space"
	* @param	bSetupUndoRedo			Whether or not any undo-redo changes should be generated
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API void OpenBracket(FText Description, bool bSetupUndoRedo = true, bool bPrintPythonCommand = false);

	/**
	* Closes a previously opened interaction bracket. Broadcasts a EBlendSpaceNotifyType::BracketClosed notify.
	*
	* @param	bPrintPythonCommand		Whether or not to print the equivalent Python command to the output log
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space")
	UE_API void CloseBracket(bool bPrintPythonCommand = false);

	struct FScopedBracket
	{
		UE_API FScopedBracket(UBlendSpaceController& InController, const FText& Description, bool bSetupUndoRedo = true);
		UE_API ~FScopedBracket();

		UBlendSpaceController& Controller;
	};

	/**
	* Whether or not Animation can be added to the blend space, or replace the animation of a sample.
	*
	* @param	InBlendSpace			Blend space to check against
	* @param	Animation				Animation to check
	* @param	OutReason				Why the animation cannot be used, when it cannot
	* @param	ReplacedSampleIndex		Index of the sample whose animation is replaced, or INDEX_NONE when adding
	*
	* @return	Whether or not the animation can be used
	*/
	static UE_API bool CanAddAnimation(const UBlendSpace& InBlendSpace, const UAnimSequence* Animation, FText& OutReason, int32 ReplacedSampleIndex = INDEX_NONE);

private:
	/** Owns a transaction outside a bracket; stays silent inside one. */
	struct FScopedOperation
	{
		FScopedOperation(UBlendSpaceController& InController, const FText& Description, bool bSetupUndoRedo);
		~FScopedOperation();

		UBlendSpaceController& Controller;
	};

	void BeginScope(const FText& Description, bool bSetupUndoRedo);
	void EndScope();

	bool ValidateBlendSpace() const;
	bool ValidateAnimationForSample(const UAnimSequence* Animation, bool bAgainstExistingSamples, int32 ExcludeSampleIndex = INDEX_NONE) const;
	static const TCHAR* CanAddAnimation_Internal(const UBlendSpace& InBlendSpace, const UAnimSequence* Animation, bool bAgainstExistingSamples, int32 ExcludeSampleIndex, FText& OutReason);
	bool ValidateSampleValue(const FVector& SampleValue, int32 OriginalIndex) const;
	bool ValidateRateScale(float RateScale) const;
	bool ValidateAxesUsable(int32 AxisBeingSet) const;
	bool ValidateAxis(int32 AxisIndex, const FBlendParameter& Parameter) const;
	bool ValidateNewSample(const UAnimSequence* Animation, const FVector& SampleValue) const;

	bool Reject(const TCHAR* RuleId, const FString& Detail) const;
	void Warn(const TCHAR* RuleId, const FString& Detail) const;
	void PrintPythonCommand(const FString& Command) const;

	static thread_local FName CurrentOperation;

	int32 ScopeDepth = 0;
	int32 ScopeTransactionIndex = INDEX_NONE;
	UPROPERTY(Transient)
	TObjectPtr<UBlendSpace> BlendSpace;
};

#undef UE_API
