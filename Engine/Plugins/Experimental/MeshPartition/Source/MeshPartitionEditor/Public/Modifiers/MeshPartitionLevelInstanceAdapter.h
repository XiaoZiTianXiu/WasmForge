// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MeshPartitionModifierComponent.h"
#include "MeshPartitionLevelInstanceAdapter.generated.h"

class UDynamicMesh;
class ILevelInstanceInterface;


namespace UE::MeshPartition
{
/**
* MeshPartition::ULevelInstanceAdapter is a MeshPartition::UModifierComponent that can be attached to a LevelInstance
* actor in the world to allow all UModifierComponents inside of that level instance to affect 
* the same MegaMesh that the adapter is set to affect.
*/
UCLASS(meta=(BlueprintSpawnableComponent))
class ULevelInstanceAdapter : public MeshPartition::UModifierComponent
{
	GENERATED_BODY()
	
public:
	ULevelInstanceAdapter();
	~ULevelInstanceAdapter();

	// UObject Implementation
	virtual void PreEditChange(FProperty* InPropertyAboutToChange) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& InPropertyChangedEvent) override;
	// End UObject Implementation

	// UActorComponent Implementation
	virtual void OnRegister() override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;
	// End UActorComponent Implementation
	
	// Begin MeshPartition::UModifierComponent Implementation
	virtual TArray<FBox> ComputeBounds() const override;
	virtual TArray<MeshPartition::UModifierComponent*> GetInteractiveProxies() override;
	virtual void OnChanged(TConstArrayView<const FBox> InBoundingBoxes, EChangeType InChangeType);
	// End MeshPartition::UModifierComponent Implementation
protected:
	void FixupModifiersInLevelInstance();
	void FixupModifierInstance(MeshPartition::UModifierComponent* InModifier);

	/**
	* Clears AffectedMeshPartition on all OwnedModifiers, empties the set, then refreshes the parent editor
	* component.
	*/
	void ReleaseOwnedModifiers();

	/**
	* Forces a synchronous rebuild of the parent editor component's CurrentModifiers list so it drops the
	* strong TObjectPtr references it holds into the level instance temp world.
	*/
	void RefreshEditorComponentModifierList();

	/**
	* Called by the engine when a new level is added to the world.
	* The adapter will check if this new level is owned by the level instance and uses this to know
	* when the level instance is ready and streamed in.
	*/
	void OnLevelAdded(ULevel* InLevel, UWorld* InWorld);

	/**
	* Symmetric to OnLevelAdded. Called by the engine when a level is removed from the world.
	* If the level being removed is the one owned by this adapter's level instance, all owned modifiers
	* have their AffectedMeshPartition cleared and the parent editor component's CurrentModifiers list is
	* refreshed so it no longer holds strong references into the level instance temp world that is about
	* to become unreachable.
	*/
	void OnLevelRemoved(ULevel* InLevel, UWorld* InWorld);

	/**
	* In the case of a LevelInstance with streaming enabled, it is not sufficient to depend on LevelAdded.
	* Each actor is loaded into the level instance independently through a sub-worldpartition so the only
	* reliable way to fixup modifiers in those actors is individually as they stream in.
	*/
	void OnLoadedActorAddedToLevel(AActor& InActor);

	/**
	* Symmetric to OnLoadedActorAddedToLevel. Called when an actor streams out of the level instance's
	* loaded level. Releases any modifiers owned by that actor so the parent editor component does not
	* retain strong references to soon-to-be-garbage objects from the level instance temp world.
	*/
	void OnLoadedActorRemovedFromLevel(AActor& InActor);

	/** Returns the owning level instance actor, or null if this component was incorrectly attached to a non-levelinstance. */
	ILevelInstanceInterface* GetOwningLevelInstance() const;

	void ForEachModifierInLevelInstance(TFunctionRef<void(MeshPartition::UModifierComponent*)> InOp) const;

private:
	TSet<MeshPartition::UModifierComponent*> OwnedModifiers;
};
} // namespace UE::MeshPartition