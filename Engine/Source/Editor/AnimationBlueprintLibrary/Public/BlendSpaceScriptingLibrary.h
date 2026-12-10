// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/BlendSpace.h"
#include "Containers/Array.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UObject/ObjectMacros.h"

#include "BlendSpaceScriptingLibrary.generated.h"

#define UE_API ANIMATIONBLUEPRINTLIBRARY_API

class UBlendSpace;
class UBlendSpaceController;
struct FBlendParameter;

UCLASS(MinimalAPI)
class UBlendSpaceScriptingLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	* Returns the controller that edits the blend space, created on first use.
	*
	* @param	BlendSpace		Blend space to edit
	*
	* @return	The controller, or null for a null blend space, a class default object or an archetype
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space", meta = (ScriptMethod))
	static UE_API UBlendSpaceController* GetController(UBlendSpace* BlendSpace);

	/**
	* Replaces the axes and samples in one undoable step; if any axis or sample is refused, the blend space is left unchanged.
	* Not supported for the blend space of a blend space graph node.
	*
	* @param	BlendSpace		Blend space to set up
	* @param	Axes			Axis parameters, at most three; axes not given keep their values
	* @param	Samples			Samples to add after the existing samples are cleared
	*
	* @return	Number of samples added, or INDEX_NONE when refused
	*/
	UFUNCTION(BlueprintCallable, Category = "Blend Space", meta = (ScriptMethod))
	static UE_API int32 Setup(UBlendSpace* BlendSpace, const TArray<FBlendParameter>& Axes, const TArray<FBlendSample>& Samples);

	/**
	* Returns the payload of a SampleMoved, SampleRemoved or SampleUpdated notify.
	*
	* @param	Payload		Payload of a modified event notification
	*
	* @return	The sample payload, or default values for a payload of another type
	*/
	UFUNCTION(BlueprintPure, Category = "Blend Space", meta = (ScriptMethod))
	static UE_API FBlendSpaceSamplePayload GetSamplePayload(const FBlendSpaceNotifyPayload& Payload);

	/**
	* Returns the payload of a SampleAdded notify.
	*
	* @param	Payload		Payload of a modified event notification
	*
	* @return	The sample added payload, or default values for a payload of another type
	*/
	UFUNCTION(BlueprintPure, Category = "Blend Space", meta = (ScriptMethod))
	static UE_API FBlendSpaceSampleAddedPayload GetSampleAddedPayload(const FBlendSpaceNotifyPayload& Payload);

	/**
	* Returns the payload of a SampleReplaced notify.
	*
	* @param	Payload		Payload of a modified event notification
	*
	* @return	The sample replaced payload, or default values for a payload of another type
	*/
	UFUNCTION(BlueprintPure, Category = "Blend Space", meta = (ScriptMethod))
	static UE_API FBlendSpaceSampleReplacedPayload GetSampleReplacedPayload(const FBlendSpaceNotifyPayload& Payload);

	/**
	* Returns the payload of an AxisChanged notify.
	*
	* @param	Payload		Payload of a modified event notification
	*
	* @return	The axis payload, or default values for a payload of another type
	*/
	UFUNCTION(BlueprintPure, Category = "Blend Space", meta = (ScriptMethod))
	static UE_API FBlendSpaceAxisPayload GetAxisPayload(const FBlendSpaceNotifyPayload& Payload);
};

#undef UE_API
