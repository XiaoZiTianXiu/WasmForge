// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "ActorToolset.generated.h"

class UBlueprint;
class UMaterialInterface;
class UPrimitiveComponent;
struct FSubobjectData;
struct FSubobjectDataHandle;
class USubobjectDataSubsystem;

/**
 * Provides tools for inspecting and modifying actors, including their transforms, labels,
 * parent-child relationships, and components.
 */
UCLASS(BlueprintType, MinimalAPI)
class UActorToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Returns the actor's human friendly name as it appears in the editor.
	 * @param Actor The actor to query.
	 * @return The label for the actor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static FString GetLabel(AActor* Actor);

	/**
	 * Sets the human-friendly name of the actor, without surrounding whitespace. Raises if the label is
	 * empty, "None", or too long.
	 * @param Actor The actor to modify.
	 * @param Label The new name for the actor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void SetLabel(AActor* Actor, const FString& Label);

	/**
	 * Returns the list of Actor tags on an actor.
	 * @param Actor The actor to query.
	 * @return The Actor tags on the actor as strings.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static TArray<FString> GetTags(AActor* Actor);

	/**
	 * Returns whether an actor has a specific Actor tag.
	 * @param Actor The actor to query.
	 * @param Tag The Actor tag to check for.
	 * @return True if the actor has the Actor tag, False otherwise.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static bool HasTag(AActor* Actor, const FString& Tag);

	/**
	 * Adds an Actor tag to an actor.
	 * @param Actor The actor to modify.
	 * @param Tag The Actor tag to add.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void AddTag(AActor* Actor, const FString& Tag);

	/**
	 * Removes an Actor tag from an actor.
	 * @param Actor The actor to modify.
	 * @param Tag The Actor tag to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void RemoveTag(AActor* Actor, const FString& Tag);

	/**
	 * Returns the position, rotation, and scale of an actor.
	 * @param Actor The actor to query.
	 * @return The world space actor transform. For an actor in a blueprint, its default root
	 *         component transform instead.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static FTransform GetActorTransform(AActor* Actor);

	/**
	 * Updates the position, rotation, and/or scale of an actor. Anything not provided keeps its
	 * current value.
	 * @param Actor The actor to modify.
	 * @param Translation The new position, or unset to keep the current one.
	 * @param Rotation The new rotation, or unset to keep the current one.
	 * @param Scale The new scale, or unset to keep the current one.
	 * @param bWorldSpace True means the values are in world space. False means relative to parent.
	 *        Has no effect on actors in blueprints, which only have a default relative transform.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void SetActorTransform(
		AActor* Actor, TOptional<FVector> Translation, TOptional<FRotator> Rotation, TOptional<FVector> Scale,
		bool bWorldSpace = true);

	/**
	 * Returns the position, rotation, and scale of a scene component.
	 * @param Component The component to query. Can be the actor's root component or any other
	 *        component in its hierarchy.
	 * @return The world space component transform. For a component in a blueprint, the transform
	 *         relative to the actor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static FTransform GetComponentTransform(USceneComponent* Component);

	/**
	 * Updates the position, rotation, and/or scale of a scene component. Anything not provided keeps
	 * its current value.
	 * @param Component The component to modify. Can be the actor's root component or any other
	 *        component in its hierarchy.
	 * @param Translation The new position, or unset to keep the current one.
	 * @param Rotation The new rotation, or unset to keep the current one.
	 * @param Scale The new scale, or unset to keep the current one.
	 * @param bWorldSpace True means the values are in world space, or for a blueprint's default
	 *        component, relative to the actor. False means relative to the component's immediate
	 *        attach parent, which may itself be offset from the actor's origin.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void SetComponentTransform(
		USceneComponent* Component, TOptional<FVector> Translation, TOptional<FRotator> Rotation,
		TOptional<FVector> Scale, bool bWorldSpace = true);

	/**
	 * Rotates an actor so its forward vector points at a world-space position.
	 * @param Actor The actor to rotate.
	 * @param Target The world-space position to face.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void LookAt(AActor* Actor, const FVector& Target);

	/**
	 * Returns the root component of an actor, if any.
	 * @param Actor The actor to query.
	 * @return The actor's root SceneComponent, or None if it has no root component.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static USceneComponent* GetRootComponent(AActor* Actor);

	/**
	 * Returns the actor that owns the specified component.
	 * @param Component The component to query.
	 * @return The actor that owns this component.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static AActor* GetComponentActor(UActorComponent* Component);

	/**
	 * Returns the parent component that this component is attached to, if any.
	 * @param Component The scene component to query.
	 * @return The parent SceneComponent if attached to one, otherwise None.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static USceneComponent* GetParentComponent(USceneComponent* Component);

	/**
	 * Sets the parent for the specified scene component.
	 *
	 * For blueprint actors, passing a component as the parent of the root promotes it to the
	 * scene root, making the current root a child of it. If the current root is a
	 * DefaultSceneRoot, Unreal will automatically remove it.
	 *
	 * @param Component The scene component to modify.
	 * @param Parent The new parent component. None will detach the component from its current parent.
	 *     Raises if the reparent fails, for example if it would attach a component to itself or to one of its
	 *     own descendants.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void SetParentComponent(USceneComponent* Component, USceneComponent* Parent = nullptr);

	/**
	 * Returns the bounding box of an actor.
	 * @param Actor The actor to query.
	 * @return The world space bounding box for the actor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static FBox GetActorBounds(AActor* Actor);

	/**
	 * Returns the components that an actor contains.
	 * @param Actor The actor to query.
	 * @param ComponentType If set, will only return components of this type.
	 * @param bIncludeEditorOnly Whether to include editor-only components, such as sprites and arrows,
	 *        which the cooker leaves out of the game.
	 * @return The components in the actor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "ActorToolset")
	static TArray<UActorComponent*> GetComponents(
		AActor* Actor, UClass* ComponentType = nullptr, bool bIncludeEditorOnly = true);

	/**
	 * Returns the materials a component draws with, including those its slots don't list, such as Nanite,
	 * landscape and overlay materials.
	 * @param Component The component to query.
	 * @return Its materials, without duplicates. Raises for a null component or a class default object.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "ActorToolset")
	static TArray<UMaterialInterface*> GetUsedMaterials(UPrimitiveComponent* Component);

	/**
	 * Adds a component to an actor instance or blueprint.
	 * @param Owner The actor blueprint, instance, or SceneComponent to add to.
	 * @param ComponentType The type of component to add.
	 * @param Name The name of the new component.
	 * @return The newly added actor component.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "ActorToolset")
	static UActorComponent* AddComponent(UObject* Owner, UClass* ComponentType, const FString& Name);

	/**
	 * Removes a component from an actor instance or blueprint. Raises if the component can't be removed.
	 * @param Component The component to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "ActorToolset")
	static void RemoveComponent(UActorComponent* Component);

	/**
	 * Returns a human-readable text diff between two actors.
	 *
	 * Compares the actors' classes, top-level properties, and per-component class and top-level
	 * properties.
	 *
	 * @param OldActor The actor whose state is the old side of the diff.
	 * @param NewActor The actor whose state is the new side of the diff.
	 * @return A line diff string. Empty when the actors are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "ActorToolset")
	static FString Diff(AActor* OldActor, AActor* NewActor);

	/**
	 * Returns a JSON-safe canonical form of an actor (or a Blueprint's CDO) for diffing.
	 *
	 * Captures the actor's class, its top-level properties, and each component's class and
	 * top-level properties. References to the actor itself (path or label) are normalized to
	 * "<actor>", and for Blueprint CDOs the generated class path is normalized to "<class>" and
	 * the reported class becomes the parent native class, so two CDOs from structurally
	 * identical Blueprints produce identical output despite their unique generated-class paths.
	 *
	 * @param Actor The actor or Blueprint CDO to canonicalize.
	 * @return The canonical state, as a JSON formatted string.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "ActorToolset")
	static FString GetCanonicalActorState(AActor* Actor);

private:
	/** Context resolved from a component: its owning Blueprint (if any) and CDO/instance actor. */
	struct FBlueprintActorContext
	{
		UBlueprint* Blueprint = nullptr;
		AActor* Actor = nullptr;
	};

	/** Returns the USubobjectDataSubsystem engine subsystem. */
	static USubobjectDataSubsystem* Sds();

	/** Populates OutHandles with the subobject handles for an actor instance or Blueprint CDO. */
	static void GetSubobjectHandles(AActor* Actor, TArray<FSubobjectDataHandle>& OutHandles);

	/**
	 * Returns the Blueprint and CDO/instance actor that own Component, handling both scene
	 * instances and blueprints. For a scene instance component, the Blueprint is null and the
	 * actor is the owning actor. For a blueprint component, both the Blueprint and its CDO actor
	 * are returned.
	 */
	static FBlueprintActorContext GetBlueprintActorContext(UActorComponent* Component);

	/** Returns the CDO for a Blueprint, or nullptr if it has none. */
	static UObject* GetDefaultObjectForBlueprint(UBlueprint* Blueprint);

	/**
	 * Composes a blueprint component template's relative transform up through its attach chain,
	 * returning its transform relative to the actor.
	 *
	 * Component templates on a Blueprint's default object have no attach parent pointer set, so
	 * the component's own world transform can't be used for this - it just returns the same
	 * value as its relative transform. The attach chain has to be walked manually via
	 * GetParentComponent (which resolves parents through the SubobjectDataSubsystem instead).
	 */
	static FTransform ComponentTransformRelativeToActor(USceneComponent* Component);

	/** Compiles Blueprint, raising and returning false if compilation reports an error. */
	static bool RequireBlueprintCompiles(UBlueprint* Blueprint);

	friend class FActorToolsetSpec;
};
