// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/SceneComponent.h"
#include "UniversalObjectLocator.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"
#include "UnrealCanvasSpatialAnnotationComponent.generated.h"

class AActor;
class UMovieSceneSequence;
class UPrimitiveComponent;

/** One 3D annotation: its prompt, group and look, and the scene actor it marks, if any. */
UCLASS(ClassGroup = (UnrealCanvas), NotBlueprintable)
class UNREALCANVASANNOTATIONS_API UUnrealCanvasSpatialAnnotationComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UUnrealCanvasSpatialAnnotationComponent();

	UPROPERTY(VisibleAnywhere, Category = "Unreal Canvas Annotation")
	FGuid Id;

	UPROPERTY(VisibleAnywhere, Category = "Unreal Canvas Annotation")
	int32 ObjectId = 0;

	/** The annotation's prompt, shown in its viewport label. */
	UPROPERTY(EditAnywhere, Interp, Category = "Unreal Canvas Annotation")
	FString Prompt;

	UPROPERTY(EditAnywhere, Category = "Unreal Canvas Annotation")
	EUnrealCanvasAnnotationGroup Group = EUnrealCanvasAnnotationGroup::Group1;

	UPROPERTY(VisibleAnywhere, Category = "Unreal Canvas Annotation")
	FLinearColor Color = FLinearColor(0.2f, 0.5f, 0.9f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Unreal Canvas Annotation", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	float FillOpacity = 0.6f;

	UPROPERTY()
	EUnrealCanvasAnnotationRenderPath RenderPath = EUnrealCanvasAnnotationRenderPath::ProxyPass;

	UPROPERTY(EditAnywhere, Category = "Unreal Canvas Annotation", meta = (EditCondition = "RenderPath == EUnrealCanvasAnnotationRenderPath::ProxyPass", EditConditionHides,
		ToolTip = "Depth-tested draws the annotation behind occluders. Always On Top draws it through them, which also makes the matte ignore occlusion for this annotation, so it is painted over anything standing in front of it."))
	EUnrealCanvasAnnotationDepthMode DepthMode = EUnrealCanvasAnnotationDepthMode::DepthTested;

	UPROPERTY(EditAnywhere, Category = "Unreal Canvas Annotation")
	bool bShowLabel = true;

	/** Scene actor or component this annotation marks in the overlay and the matte. Empty for a placed region. Change it with SetTarget. */
	UPROPERTY(VisibleAnywhere, Category = "Unreal Canvas Annotation", meta = (AllowedLocators = "Actor,SequenceSpawnable"))
	FUniversalObjectLocator Target;

	void ApplyGroupColor() { Color = UnrealCanvasAnnotationGroups::GroupColorLinear(Group); }

	/** Returns true when this annotation marks a scene object instead of drawing a proxy shape of its own. */
	bool HasTarget() const { return !Target.IsEmpty(); }

	/**
	 * Points the annotation at an actor, or at one of the actor's primitive components when Component is set.
	 * Marks the whole actor when Component belongs to another actor. The caller must call Modify first.
	 */
	void SetTarget(AActor* Actor, UPrimitiveComponent* Component = nullptr);

	/** Points the annotation at the actor's component with that name, which may not exist yet. An empty name marks the whole actor. */
	void SetTarget(AActor* Actor, const FString& ComponentName);

	/**
	 * Points the annotation at whatever the spawnable binding BindingID of Sequence spawns for its reference BindingIndex, or at
	 * the spawn's component with that name. The target resolves only while a player of the sequence has it spawned.
	 * The caller must call Modify first.
	 */
	void SetSpawnableTarget(UMovieSceneSequence& Sequence, const FGuid& BindingID, int32 BindingIndex, const FString& ComponentName);

	/** Returns the name of the resolved target component, or an empty string when the annotation marks a whole actor or is unresolved. */
	FString GetResolvedTargetComponentName();

	/**
	 * Returns the target actor or component, or null while it is not loaded or no longer exists.
	 * Resolves the target again when it is dirty or stale, and once a second while it is unresolved.
	 */
	UObject* GetResolvedTarget();

	/** Returns the resolved target actor, or the owner of a resolved target component. Resolves again like GetResolvedTarget. */
	AActor* GetResolvedTargetActor();

	/** Returns the target as last resolved, without resolving again. Still valid right after the target is renamed. */
	UObject* GetLastResolvedTarget() const { return ResolvedTarget.Get(); }

	/**
	 * Marks the target's primitives with the group's stencil, resolving the target again when needed.
	 * Changes the primitives in memory only, and never dirties their package. Call RestoreTargetMarking
	 * before the target's package is saved, or the stencil is saved with it.
	 */
	void RefreshTargetMarking();

	/** Unmarks the target's primitives. Each primitive gets its own settings back once no annotation marks it. */
	void RestoreTargetMarking();

	/** Makes the next GetResolvedTarget resolve the target again. */
	void MarkTargetDirty() { bTargetDirty = true; }

	//~ Begin UActorComponent Interface
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	//~ End UActorComponent Interface

#if WITH_EDITOR
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditImport() override;
	virtual void PostEditUndo() override;
#endif

private:
	/** Resolves Target again and restarts the retry timer. */
	void ResolveTarget();

	/** Target as last resolved. */
	TWeakObjectPtr<UObject> ResolvedTarget;

	/** Time at which an unresolved target is resolved again, in FPlatformTime seconds. */
	double NextUnresolvedRetryTime = 0.0;

	/** True when the next GetResolvedTarget resolves the target again. */
	bool bTargetDirty = true;
};
