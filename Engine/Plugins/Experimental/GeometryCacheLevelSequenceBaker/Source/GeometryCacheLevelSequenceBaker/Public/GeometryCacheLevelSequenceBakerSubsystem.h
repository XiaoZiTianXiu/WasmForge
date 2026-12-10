// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "MovieSceneBindingProxy.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "GeometryCacheLevelSequenceBakerSubsystem.generated.h"

class UGeometryCache;
class UMovieSceneSequence;

#define UE_API GEOMETRYCACHELEVELSEQUENCEBAKER_API

/** Completes with the Geometry Cache a bake created. */
UCLASS(MinimalAPI)
class UGeometryCacheBakeAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Geometry Cache")
	TObjectPtr<UGeometryCache> Value;

	bool SetValue(TObjectPtr<UGeometryCache> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Script access to baking the skeletal meshes of a Level Sequence to a Geometry Cache, as Sequencer's Bake Geometry Cache action does. */
UCLASS(MinimalAPI)
class UGeometryCacheLevelSequenceBakerSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Bake the skeletal meshes of Sequence's bindings over its playback range into a new Geometry Cache asset, as the
	 * Bake Geometry Cache action does but without dialogs. Sequence must be the one focused in the active Sequencer,
	 * which plays the range twice while baking; don't seek, pause or change focus in Sequencer until the result
	 * completes, or the bake fails. Only one bake can run at a time. The new asset is created unsaved.
	 *
	 * @param Sequence           The sequence to bake. Must be focused in the active Sequencer.
	 * @param PackageName        Long package name of the new asset, such as /Game/GeometryCaches/MyCache. Nothing may already exist there.
	 * @param Bindings           The bindings to bake, all from Sequence. Empty bakes every binding. A binding whose parent is also baked is skipped, since baking an actor bakes all of its skeletal mesh components.
	 * @param NumSamplesPerFrame How many samples to take per display-rate frame, from 1 to 100.
	 * @return A result that completes with the new Geometry Cache. It fails if the bake cannot start, no skeletal mesh
	 *         geometry is captured, Sequencer closes or its playback is interrupted, or the bake is canceled with
	 *         CancelBake or, for an MCP caller, through the call's cancellation.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UGeometryCacheBakeAsyncResult* BakeToGeometryCacheAsync(
		UMovieSceneSequence* Sequence,
		const FString& PackageName,
		const TArray<FMovieSceneBindingProxy>& Bindings,
		int32 NumSamplesPerFrame = 1);

	/** Whether a Geometry Cache bake is in progress, from script or from the Bake Geometry Cache action. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API bool IsBaking() const;

	/**
	 * Cancel the Geometry Cache bake in progress, from script or from the Bake Geometry Cache action. The bake stops on
	 * the next editor tick and its result fails as canceled. Returns whether a bake was in progress.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API bool CancelBake();

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	UE_API virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End IToolsetProvider
};

#undef UE_API
