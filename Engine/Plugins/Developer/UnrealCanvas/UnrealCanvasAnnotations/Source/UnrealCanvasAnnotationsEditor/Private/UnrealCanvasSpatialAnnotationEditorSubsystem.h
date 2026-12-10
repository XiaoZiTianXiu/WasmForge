// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Math/Transform.h"
#include "Misc/Guid.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/ObjectPtr.h"

#include "UnrealCanvasSpatialAnnotationTypes.h"
#include "UnrealCanvasSpatialAnnotationsSettings.h"

#include "UnrealCanvasSpatialAnnotationEditorSubsystem.generated.h"

class AActor;
class UPrimitiveComponent;
class UStaticMesh;
class UUnrealCanvasSpatialAnnotationComponent;

/** A 3D spatial annotation in the editor level. */
USTRUCT(BlueprintType)
struct FUnrealCanvasSpatialAnnotationInfo
{
	GENERATED_BODY()

	/** The handle the subsystem's other functions take. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	TObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Annotation;

	/** Stable across saves; the `id` the MCP annotation tools report. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	FGuid Id;

	/** The annotation's value in the object-id matte. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	int32 ObjectId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	FString Prompt;

	/** Colour group 1-8: 1 red, 2 blue, 3 green, 4 orange, 5 pink, 6 purple, 7 cyan, 8 lime. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	int32 Group = 1;

	/** The annotation's own actor. It is never listed in the Scene Outliner. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	TObjectPtr<AActor> AnnotationActor;

	/** The scene actor the annotation marks; null for a placed proxy region, or while the target is not loaded. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	TObjectPtr<AActor> Target;

	/** The one primitive component of Target the annotation marks; null when it marks all of Target. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	TObjectPtr<UPrimitiveComponent> TargetComponent;

	/** The saved reference to the target, as Universal Object Locator text. Empty for a placed proxy region. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	FString TargetLocator;

	/** True when the target is loaded and found, and always for a proxy region. False while TargetLocator names an actor that is not loaded or no longer exists. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	bool bTargetResolved = true;

	/** True for a placed proxy region, false for an annotation on a scene actor. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	bool bIsProxy = false;

	/** Saved with the level; false for scratch work, which leaves no trace in it. */
	UPROPERTY(BlueprintReadOnly, Category = "Unreal Canvas|Annotations")
	bool bPersisted = false;
};

/**
 * Places, edits and removes the 3D spatial annotations in the editor level, and controls how they display.
 *
 * An annotation is either a placed proxy region (a shape that only draws into the annotation passes) or an
 * annotation on a scene actor, whose meshes are marked in the matte. Each carries a prompt and a colour group.
 * Every annotation is its own actor, which the Scene Outliner does not list. An annotation on a scene actor
 * lives in that actor's level and references it, so the scene actor itself is never changed on disk.
 * Duplicating, copying, renaming or moving a scene actor to another level carries its annotations along.
 * Deleting or cutting a scene actor removes its annotations in the same undo step.
 * Creating and editing follow the "Persist New Annotations To Level" setting: scratch annotations never
 * dirty or reach the level.
 *
 * Functions that take a group number accept 1-8 (1 red, 2 blue, 3 green, 4 orange, 5 pink, 6 purple, 7 cyan,
 * 8 lime). The level editor must be up: an app without a level has nothing to annotate.
 * Errors raise a message that starts with [Code:Argument], where Code is InvalidArgument, NotFound, ReadOnly
 * or OperationFailed and Argument names the parameter to fix. Every write to an annotation is one undo step.
 * Group visibility, display and setting changes are not undoable.
 */
UCLASS()
class UUnrealCanvasSpatialAnnotationEditorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}

	virtual UObject* ResolveToolDispatchTarget() const override;

	/**
	 * Place a proxy region carrying a prompt.
	 *
	 * @param Prompt The edit instruction for the region; may be empty for a region that only masks.
	 * @param Transform World transform. Scale 1 is a 100 cm shape.
	 * @param Group Colour group 1-8, or 0 for the active group (see GetActiveGroup).
	 * @param Shape The proxy's shape.
	 * @return The new annotation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	FUnrealCanvasSpatialAnnotationInfo PlaceAnnotation(
		const FString& Prompt,
		const FTransform& Transform,
		int32 Group = 0,
		EUnrealCanvasAnnotationShape Shape = EUnrealCanvasAnnotationShape::Cube);

	/**
	 * Annotate a scene actor, so its meshes are marked in the matte. Annotating it again replaces the prompt.
	 * The annotation is a hidden actor in the scene actor's level, so the scene actor stays unchanged and selectable.
	 *
	 * @param Actor An actor with at least one primitive component, in the editor level. Not an annotation, and not
	 *              inside a level instance that is not being edited.
	 * @param Prompt The edit instruction; empty tags the actor without one.
	 * @param Group Colour group 1-8, or 0 for the active group.
	 * @param bShowLabel Whether the viewport shows the prompt label.
	 * @return The actor's annotation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	FUnrealCanvasSpatialAnnotationInfo AnnotateActor(AActor* Actor, const FString& Prompt, int32 Group = 0, bool bShowLabel = true);

	/** List every annotation in the editor level, proxies and annotated actors alike, unresolved targets included. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	TArray<FUnrealCanvasSpatialAnnotationInfo> GetAnnotations() const;

	/** Find an annotation by the id an MCP tool or GetAnnotations reported. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	FUnrealCanvasSpatialAnnotationInfo FindAnnotation(const FGuid& Id) const;

	/**
	 * Return the annotations of the selected actors, in selection order. A selected annotation actor gives its own
	 * annotation, and a selected scene actor gives the annotations that mark it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	TArray<FUnrealCanvasSpatialAnnotationInfo> GetSelectedAnnotations() const;

	/** Replace the editor selection with these annotations' own actors. An empty array clears the selection. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SelectAnnotations(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& Annotations);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationPrompt(UUnrealCanvasSpatialAnnotationComponent* Annotation, const FString& Prompt);

	/** Recolour an annotation into another group, 1-8. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationGroup(UUnrealCanvasSpatialAnnotationComponent* Annotation, int32 Group);

	/**
	 * Set how opaque the annotation's overlay fill is, from 0 (outline only) to 1. Annotated scene actors share
	 * one opacity per group: the first one in GetAnnotations order wins.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationFillOpacity(UUnrealCanvasSpatialAnnotationComponent* Annotation, float FillOpacity);

	/** Show or hide this annotation's prompt label in the viewport. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationLabelVisible(UUnrealCanvasSpatialAnnotationComponent* Annotation, bool bVisible);

	/**
	 * Draw a proxy region behind occluders or through them. Annotated scene actors are refused: they follow
	 * SetAnnotatedActorsAlwaysOnTop instead.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationDepthMode(UUnrealCanvasSpatialAnnotationComponent* Annotation, EUnrealCanvasAnnotationDepthMode DepthMode);

	/** Change a proxy region's shape. An annotation on a scene actor takes the actor's own shape and is refused. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationShape(UUnrealCanvasSpatialAnnotationComponent* Annotation, EUnrealCanvasAnnotationShape Shape);

	/** Give a proxy region any static mesh as its shape. Annotations on scene actors are refused. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationMesh(UUnrealCanvasSpatialAnnotationComponent* Annotation, UStaticMesh* Mesh);

	/**
	 * Move a proxy region. Annotations on scene actors are refused: they follow their target.
	 *
	 * @param Transform World transform. Scale 1 is a 100 cm shape.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationTransform(UUnrealCanvasSpatialAnnotationComponent* Annotation, const FTransform& Transform);

	/**
	 * Point an annotation on a scene actor at another target. Proxy regions are refused.
	 *
	 * @param Actor The new target, in the same level as the annotation's current target.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotationTarget(UUnrealCanvasSpatialAnnotationComponent* Annotation, AActor* Actor);

	/** Remove an annotation with its own actor. A scene actor it marked stays, and loses its matte marking. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void RemoveAnnotation(UUnrealCanvasSpatialAnnotationComponent* Annotation);

	/**
	 * Remove the annotations of these annotation actors and the annotations that mark these scene actors:
	 * the inverse of annotating them. Scene actors are never deleted.
	 *
	 * @return How many annotations were removed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	int32 RemoveAnnotationsFromActors(const TArray<AActor*>& Actors);

	/** @return How many annotations were removed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	int32 RemoveAllAnnotations();

	/** The colour groups shown in the viewport overlay and the matte, in ascending order. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	TArray<int32> GetVisibleGroups() const;

	/**
	 * Show only these colour groups. If the active group ends up hidden it moves to the lowest visible one.
	 *
	 * @param Groups At least one group, each 1-8. ShowAllGroups restores every group.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetVisibleGroups(const TArray<int32>& Groups);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void ShowAllGroups();

	/** Show only this group, 1-8, and make it the active group. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void IsolateGroup(int32 Group);

	/** The group, 1-8, that new annotations join when no group is given. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	int32 GetActiveGroup() const;

	/** Set the group, 1-8, that new annotations join. It must be visible, or they would not show. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetActiveGroup(int32 Group);

	/** Whether the viewport draws the prompt labels. Each annotation can also hide its own (bShowLabel). */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	bool AreLabelsVisible() const;

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetLabelsVisible(bool bVisible);

	/** Whether the viewport draws the coloured annotation overlay. The matte and passes do not depend on it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	bool IsOverlayVisible() const;

	/** Show or hide the viewport overlay. The editor turns it on by itself only once, the first time there is something to show. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetOverlayVisible(bool bVisible);

	/**
	 * Save every scratch annotation with the level from now on.
	 *
	 * @return How many annotations were scratch work before the call.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	int32 PersistAnnotations();

	/** Whether new annotations are saved with the level (the default) or are scratch work. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	bool ShouldPersistNewAnnotations() const;

	/** For this editor session; Project Settings > Plugins > Unreal Canvas Spatial Annotations saves it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetPersistNewAnnotations(bool bPersist);

	/** Whether annotated scene actors draw through occluders, which also makes the matte ignore occlusion. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	bool AreAnnotatedActorsAlwaysOnTop() const;

	/** For this editor session; Project Settings saves it. Proxies use their own DepthMode instead. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetAnnotatedActorsAlwaysOnTop(bool bAlwaysOnTop);

	/** Where in the frame the viewport capture reads colour. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	EUnrealCanvasAnnotationCaptureStage GetCaptureStage() const;

	/** For this editor session; Project Settings saves it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	void SetCaptureStage(EUnrealCanvasAnnotationCaptureStage Stage);
};
