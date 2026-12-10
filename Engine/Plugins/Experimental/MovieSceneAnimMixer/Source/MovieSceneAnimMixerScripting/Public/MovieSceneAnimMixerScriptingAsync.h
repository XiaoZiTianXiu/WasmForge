// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "Templates/Function.h"
#include "Templates/Casts.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UAsyncFunctionResultVoid;
class UMovieSceneAnimationMixerTrack;

#define UE_API MOVIESCENEANIMMIXERSCRIPTING_API

/**
 * Asynchronous completion shared by animation mixer scripting. Each kind of item a mixer layer holds is added by its own
 * script function, in the plugin that owns the item type: the function checks its own arguments and passes AddToLayerAsync
 * a creator that sets the item up the way that type's add menu does.
 */
namespace UE::MovieSceneAnimMixerScripting
{
	/**
	 * Runs Complete, which must complete Result, once the editor has ticked after a change so a Sequencer showing
	 * the change has rebuilt its outliner. Without a running editor UI there is nothing to wait for, so Complete runs
	 * before this returns.
	 */
	UE_API void CompleteAfterEditorTick(UAsyncFunctionResult* Result, TUniqueFunction<void()>&& Complete);

	/** CompleteAfterEditorTick for a result with no value. */
	UE_API void CompleteAfterEditorTick(UAsyncFunctionResultVoid* Result);

	/** What an item takes up on a layer: sections share a layer, and a child track needs a layer of its own. */
	enum class EMixerLayerItem : uint8
	{
		Section,
		ChildTrack,
	};

	/**
	 * The binding that owns Track, which every item added to its layers is bound through. Returns an invalid GUID with
	 * OutError set when Track is not in a sequence or no binding owns it.
	 */
	UE_API FGuid FindOwningBinding(const UMovieSceneAnimationMixerTrack* Track, FString& OutError);

	/**
	 * Whether the sequence holding Track may reference Asset: an asset visible in this editor that passes the editor's
	 * asset reference filter for the sequence. Objects in the transient package are always accepted.
	 */
	UE_API bool CanReferenceAsset(const UMovieSceneAnimationMixerTrack* Track, const UObject* Asset, FString& OutError);

	/**
	 * Converts a display-rate frame of Track's sequence to its tick resolution, checking that an item starting there and
	 * lasting DurationSeconds stays inside the frame range the sequence can represent.
	 */
	UE_API bool DisplayFrameToTick(const UMovieSceneAnimationMixerTrack* Track, int32 DisplayFrame, double DurationSeconds,
		FFrameNumber& OutTickFrame, FString& OutError);

	/**
	 * Adds one item to a layer of Track. Checks that Track can be edited by script and that LayerIndex names a layer
	 * that can take the item, or equals the layer count to append one, and runs CanCreate for the item's own arguments.
	 * Then runs Create inside an undo transaction named TransactionName. Create adds the item to the layer at LayerIndex,
	 * set up the way the item's add menu sets it up, and returns it; or returns null with OutError set and the track
	 * unchanged. Returns the added item, or null with OutError set.
	 */
	UE_API UObject* AddToLayer(
		UMovieSceneAnimationMixerTrack* Track,
		int32 LayerIndex,
		EMixerLayerItem Item,
		const FText& TransactionName,
		TFunctionRef<bool(FString& OutError)> CanCreate,
		TFunctionRef<UObject*(FString& OutError)> Create,
		FString& OutError);

	/**
	 * AddToLayer returning a new ResultType, which completes with the added ItemType once the editor has ticked, or fails
	 * with an error prefixed by FunctionName. ResultType::SetValue must accept an ItemType*.
	 */
	template<typename ResultType, typename ItemType>
	ResultType* AddToLayerAsync(
		const TCHAR* FunctionName,
		UMovieSceneAnimationMixerTrack* Track,
		int32 LayerIndex,
		EMixerLayerItem Item,
		const FText& TransactionName,
		TFunctionRef<bool(FString& OutError)> CanCreate,
		TFunctionRef<ItemType*(FString& OutError)> Create)
	{
		ResultType* Result = NewObject<ResultType>();
		FString Error;
		ItemType* Added = Cast<ItemType>(AddToLayer(Track, LayerIndex, Item, TransactionName, CanCreate,
			[&Create](FString& OutError) -> UObject*
			{
				return Create(OutError);
			},
			Error));
		if (!Added)
		{
			Result->SetError(FString::Printf(TEXT("%s: %s"), FunctionName, *Error));
			return Result;
		}

		CompleteAfterEditorTick(Result, [Result, Function = FString(FunctionName), WeakAdded = TWeakObjectPtr<ItemType>(Added)]()
		{
			if (ItemType* LiveItem = WeakAdded.Get())
			{
				Result->SetValue(LiveItem);
			}
			else
			{
				Result->SetError(Function + TEXT(": the added item was removed before the editor refreshed"));
			}
		});
		return Result;
	}
}

#undef UE_API
