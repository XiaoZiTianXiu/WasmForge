// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "MovieSceneBindingProxy.h"
#include "SequencerDirectorToolset.generated.h"

class UBlueprint;
class UMovieSceneSequence;
class UMovieSceneEventSectionBase;
class UK2Node_FunctionEntry;

/**
 * Sequencer Director Blueprint toolset.
 *
 * - GetOrCreateDirectorBlueprint(sequence) returns a UBlueprint handle that
 *   BlueprintToolset (AddFunctionGraph, AddFunctionParam, CreateNode,
 *   ConnectPins, CompileBlueprint, ...) and BlueprintDslToolset.Write operate
 *   on. Use it when the Director BP work needs low-level node authoring.
 *
 * - AddEventKey(...) is a one-call wrapper that creates the endpoint on the
 *   Director BP, builds the FMovieSceneEvent, and adds the key on the event
 *   section's channel, for the simple "fire MyFunc on Player at frame N" case.
 *
 * - CreateDynamicBindingResolver(...) creates a resolver function endpoint
 *   on the Director BP and binds it to the binding's FMovieSceneDynamicBinding.
 *   Returns the K2Node_FunctionEntry so callers can author the function body
 *   via BlueprintToolset.CreateNode / ConnectPins.
 *
 * - CreateConditionEndpoint(...) does the same for a section or track condition.
 */
UCLASS(BlueprintType)
class USequencerDirectorToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Return the Director Blueprint owned by the sequence, creating it if
	 * one does not yet exist. Returns nullptr if the sequence type does not
	 * support a Director Blueprint (e.g. a UTemplateSequence variant that
	 * has no director-BP class registered).
	 *
	 * Once you have the UBlueprint handle, drive BlueprintToolset against it for
	 * low-level authoring - AddFunctionGraph, AddFunctionParam, CreateNode,
	 * ConnectPins, CompileBlueprint - or BlueprintDslToolset.Write for a
	 * textual graph description.
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Write"), Category = "Sequencer|Director")
	static UBlueprint* GetOrCreateDirectorBlueprint(UMovieSceneSequence* Sequence);

	/**
	 * Author a complete event key end-to-end on an Event track section.
	 *
	 * Equivalent of the three-step manual flow:
	 *   1. SequencerToolsFunctionLibrary::CreateQuickBinding to create an
	 *      endpoint on the Director Blueprint that calls FunctionName on
	 *      BoundObject (or its class).
	 *   2. SequencerToolsFunctionLibrary::CreateEvent to wrap the endpoint
	 *      in a FMovieSceneEvent bound to the event section.
	 *   3. Find the event channel on the section and add a key at Frame
	 *      carrying the FMovieSceneEvent value.
	 *
	 * @param Sequence       The LevelSequence that owns the event track + section.
	 * @param EventSection   The MovieSceneEventTriggerSection (or compatible) that the key lands on.
	 * @param BoundObject    Object whose method or class member will be called by the event. Typically an actor instance resolved from a sequence binding.
	 * @param FunctionName   Reflected UFUNCTION name on BoundObject's class (e.g. "SetActorScale3D"), NOT the spaced Blueprint-editor display name. CreateQuickBinding resolves it via UClass::FindFunctionByName, so a display name is rejected.
	 * @param Frame          Display-rate frame on the section where the event key is placed.
	 * @param bCallInEditor  When true, the event will also fire during editor scrub (matches the CustomEvent's CallInEditor flag).
	 *
	 * Payload parameters: this entry point supplies no payload values, so any
	 * parameters the target function takes are left unset and default-construct
	 * when the event fires. That is fine for the common cases, but if you need
	 * explicit argument values, author the event through
	 * GetOrCreateDirectorBlueprint and BlueprintToolset instead. A warning naming the
	 * defaulted parameters is logged when the function takes any.
	 *
	 * @return True on success. False if any step failed; check the editor log for the specific failure (most often an unresolvable BoundObject/FunctionName pair).
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Write"), Category = "Sequencer|Director")
	static bool AddEventKey(
		UMovieSceneSequence* Sequence,
		UMovieSceneEventSectionBase* EventSection,
		UObject* BoundObject,
		const FString& FunctionName,
		int32 Frame,
		bool bCallInEditor = true);

	/**
	 * Create a dynamic-binding resolver function endpoint on the sequence's
	 * Director Blueprint and wire it to the binding's
	 * FMovieSceneDynamicBinding so the binding is resolved at runtime by the
	 * generated function.
	 *
	 * Generates a function graph named after FunctionName whose entry node
	 * returns a FMovieSceneDynamicBindingResolveResult. The function body is
	 * left empty by design - callers author it via BlueprintToolset
	 * (e.g. drop a "GetPlayerPawn" node, connect its return to the entry's
	 * Object pin via a MakeStruct FMovieSceneDynamicBindingResolveResult).
	 *
	 * The returned UK2Node_FunctionEntry is the entry-point node of the new
	 * function graph; pass it by name lookup to BlueprintToolset calls that
	 * take node references.
	 *
	 * After authoring the body, call BlueprintToolset.CompileBlueprint on the
	 * Director BP to populate FMovieSceneDynamicBinding's CompiledFunctionName.
	 * Otherwise the resolver will be silently skipped at runtime.
	 *
	 * @param Sequence      The LevelSequence that owns the binding.
	 * @param Binding       The MovieSceneBindingProxy whose backing binding is a MovieSceneReplaceableDirectorBlueprintBinding (or a custom-binding variant carrying a FMovieSceneDynamicBinding).
	 * @param FunctionName  Name of the resolver function graph to create on the Director BP.
	 *
	 * @return The K2Node_FunctionEntry for the new function. nullptr on failure (binding has no dynamic binding, sequence has no director BP, or function name collides).
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Write"), Category = "Sequencer|Director")
	static UK2Node_FunctionEntry* CreateDynamicBindingResolver(
		UMovieSceneSequence* Sequence,
		const FMovieSceneBindingProxy& Binding,
		const FString& FunctionName);

	/**
	 * Create a Director Blueprint Condition function endpoint on the sequence's
	 * Director Blueprint and bind it to a director-blueprint condition on the
	 * given host (a section, a whole track, or a single track row), so the host
	 * only evaluates at runtime when the function returns true.
	 *
	 * If the host has no condition, a Director Blueprint Condition is created on
	 * it; if it already has one, that condition is reused. A host carrying a
	 * different condition type (e.g. a platform or group condition) is rejected -
	 * clear it first via MovieSceneConditionExtensions.ClearSectionCondition or
	 * ClearTrackCondition.
	 *
	 * Generates a function graph named after FunctionName whose entry node takes
	 * an FMovieSceneConditionContext and returns a bool. The body is left empty by
	 * design - author it via BlueprintToolset, then call
	 * BlueprintToolset.CompileBlueprint on the Director BP so the condition's
	 * CompiledFunctionName is populated; without that the condition is skipped at
	 * runtime. The returned UK2Node_FunctionEntry is the new function's entry node.
	 *
	 * Scope, CheckFrequency, bEditorForceTrue and payload variables are EditAnywhere
	 * on the condition; set them via set_editor_property on the condition UObject,
	 * obtained from the native accessor (e.g. section.get_section_condition()).
	 * Retrieve the condition object before editing its properties; a class-path
	 * string is not an object reference.
	 *
	 * @param Sequence      The LevelSequence that owns the host.
	 * @param ConditionHost A UMovieSceneSection or UMovieSceneTrack to gate.
	 * @param FunctionName  Name of the condition function graph to create on the Director BP.
	 * @param RowIndex      For a track host, the row to gate; -1 gates the whole track. Ignored for a section host.
	 *
	 * @return The K2Node_FunctionEntry for the new function. nullptr on failure (invalid host, host carries a non-director condition, sequence has no director BP, or name collision).
	 */
	UFUNCTION(BlueprintCallable, meta = (AICallable, AIAccessMode = "Write"), Category = "Sequencer|Director")
	static UK2Node_FunctionEntry* CreateConditionEndpoint(
		UMovieSceneSequence* Sequence,
		UObject* ConditionHost,
		const FString& FunctionName,
		int32 RowIndex = -1);

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
};
