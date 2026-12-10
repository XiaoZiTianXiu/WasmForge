// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SmartObjectTypes.h"
#include "SmartObjectAnnotation.generated.h"

struct FSmartObjectVisualizationContext;
class FGameplayDebuggerCategory;
struct FSmartObjectSlotView;
class USmartObjectDefinition;
struct FSmartObjectAnnotationGameplayDebugContext;

/**
 * Base class for Smart Object Slot annotations. Annotation is a specific type of slot definition data that has methods to visualize it.
 */
USTRUCT(BlueprintType, meta=(Hidden))
struct FSmartObjectSlotAnnotation : public FSmartObjectDefinitionData
{
	GENERATED_BODY()
	virtual ~FSmartObjectSlotAnnotation() override = default;

#if WITH_EDITOR
	// @todo: Try to find a way to add visualization without requiring virtual functions.

	/** Methods to override to draw 3D visualization of the annotation. */
	virtual void DrawVisualization(FSmartObjectVisualizationContext& VisContext) const {}

	/** Methods to override to draw canvas visualization of the annotation. */
	virtual void DrawVisualizationHUD(FSmartObjectVisualizationContext& VisContext) const {}

	/**
	 * Called in editor to adjust the transform of the annotation.
	 * @param SlotTransform World space transform of the slot.
	 * @param DeltaTranslation World space delta translation to apply.
	 * @param DeltaRotation World space delta rotation to apply.
	 **/
	virtual void AdjustWorldTransform(const FTransform& SlotTransform, const FVector& DeltaTranslation, const FRotator& DeltaRotation) {}
#endif // WITH_EDITOR

	/** @return true if the annotation has transform. Annotations with transforms can be selected and edited in the editor viewport. */
	virtual bool HasTransform() const { return false; }

	/**
	 * Returns the world space transform of the annotation.
	 * @param SlotTransform World space transform of the slot.
	 * @return World space transform of the annotation.
	 */
	virtual FTransform GetAnnotationWorldTransform(const FTransform& SlotTransform) const { return FTransform(); };

#if WITH_GAMEPLAY_DEBUGGER_MENU
	virtual void CollectDataForGameplayDebugger(FSmartObjectAnnotationGameplayDebugContext& DebugContext) const {}
#endif // WITH_GAMEPLAY_DEBUGGER_MENU
};

/**
 * Context passed to CollectDataForGameplayDebugger to show gameplay debugger information.
 */
struct FSmartObjectAnnotationGameplayDebugContext
{
	explicit FSmartObjectAnnotationGameplayDebugContext(FGameplayDebuggerCategory& InCategory, const USmartObjectDefinition& InDefinition)
		: Category(InCategory)
		, Definition(InDefinition)
	{
	}
	
	FGameplayDebuggerCategory& Category;
	const USmartObjectDefinition& Definition;
	const AActor* SmartObjectOwnerActor = nullptr;
	const AActor* DebugActor = nullptr;
	FTransform SlotTransform;
	FVector ViewLocation;
	FVector ViewDirection;
};
