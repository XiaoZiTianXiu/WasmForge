// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "UnrealCanvasSpatialAnnotationToolset.generated.h"

/**
 * Exposes the 3D spatial annotation tools to the in-editor AI Assistant.
 *
 * The assistant discovers tools through ToolsetRegistry, whereas these tools are registered
 * MCP-native (DECLARE_UNREALCANVAS_MCP_TOOL). The engine adapter only bridges ToolsetRegistry INTO
 * the MCP server and never the reverse, so without this class the annotation tools stay
 * invisible to the assistant even though they serve correctly on the MCP port.
 *
 * Every function delegates to the matching MCP tool's Run(), so both surfaces share one
 * implementation of the actual work. Each wrapper validates its own arguments first; see its doc.
 */
UCLASS()
class UUnrealCanvasSpatialAnnotationToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Lists every 3D spatial annotation in the level, with its id, objectId, prompt, colour,
	 * colour group (1-8), world location, its own hidden actor and, for an annotated actor, the
	 * target locator and whether it resolved.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	static FString ListAnnotations();

	/**
	 * Returns the annotations with their on-screen rects, as the JSON the image pipeline consumes.
	 * Each entry carries a `visible` flag that is false when the annotation is out of frustum OR its
	 * colour group is hidden - so an isolate/show call shows up there, not by dropping entries.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "Unreal Canvas|Annotations")
	static FString GatherVisibleAnnotations();

	/**
	 * Places a new 3D annotation proxy box carrying a spatial prompt.
	 *
	 * @param Prompt	The edit instruction bound to this annotation (required).
	 * @param Group		Colour group 1-8 (1 red, 2 blue, 3 green, 4 orange, 5 pink, 6 purple,
	 *					7 cyan, 8 lime). Omit to use the active group, which the Spatial Annotation
	 *					mode's Group menu sets, and IsolateAnnotationGroup sets to the soloed group.
	 * @param Location	World location in cm; omit to spawn in front of the camera.
	 * @param Rotation	Rotation in degrees; omit for unrotated.
	 * @param Scale		Proxy box scale in cm; omit for the default size. A value <= 0 is ignored
	 *					(the default size is used) rather than reported as an error.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	static FString PlaceAnnotation(
		const FString& Prompt,
		TOptional<int32> Group,
		TOptional<FVector> Location,
		TOptional<FRotator> Rotation,
		TOptional<double> Scale);

	/**
	 * Changes an existing annotation's prompt and/or colour group.
	 *
	 * @param Id		The annotation's id, as returned by ListAnnotations (required).
	 * @param Prompt	New prompt text; omit to leave the prompt unchanged. An empty string is treated the same way (ignored), not as a request to clear it.
	 * @param Group		New colour group 1-8; omit to leave the group unchanged.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	static FString UpdateAnnotation(const FString& Id, TOptional<FString> Prompt, TOptional<int32> Group);

	/**
	 * Deletes one annotation.
	 *
	 * @param Id	The annotation's id, as returned by ListAnnotations.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	static FString RemoveAnnotation(const FString& Id);

	/**
	 * Deletes the selected annotations and every annotation of the currently selected actors - the
	 * inverse of annotating a selection. Selected scene actors stay. Use RemoveAnnotation for an id.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	static FString RemoveAnnotationsFromSelection();

	/**
	 * Shows a single colour group and hides the rest, so the annotation guide marks one target.
	 * Use this to work through annotations one group at a time; ShowAllAnnotationGroups restores.
	 * Also makes Group the active group, so a later PlaceAnnotation without an explicit Group
	 * lands in the group you just soloed rather than in a hidden one.
	 *
	 * @param Group		Colour group to solo, 1-8.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	static FString IsolateAnnotationGroup(int32 Group);

	/**
	 * Shows a specific set of colour groups and hides every other one. If the active group ends up
	 * hidden it moves to the lowest group still visible, so a later PlaceAnnotation without an
	 * explicit Group stays visible.
	 *
	 * @param Groups	Colour groups to show, each 1-8. Must list at least one: an entry outside that
	 *					range is an error, and an empty array is refused so that omitting the argument
	 *					cannot silently hide every annotation. Use ShowAllAnnotationGroups to restore.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	static FString SetVisibleAnnotationGroups(const TArray<int32>& Groups);

	/** Makes every annotation colour group visible again, undoing an isolate or set-visible call.
	 *  Nothing is hidden afterwards, so the active group keeps whatever value it had. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "Unreal Canvas|Annotations")
	static FString ShowAllAnnotationGroups();
};
