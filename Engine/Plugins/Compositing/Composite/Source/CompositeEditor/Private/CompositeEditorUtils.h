// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "UObject/ObjectPtr.h"
#include "UObject/UnrealType.h"

class ACompositeActor;
class ICompositePassListOwner;
class UCompositeLayerBase;
class UCompositePassBase;
enum class ECompositeMeshVisualizationMode : uint8;

namespace UE::CompositeEditor::Private
{
	/** Object path of the material parameter collection that carries the composite mesh visualization scalar. */
	inline constexpr const TCHAR* CompositeMPCPath = TEXT("/Composite/Materials/MPC_Composite.MPC_Composite");

	/** Scalar parameter on MPC_Composite that drives the composite mesh visualization. */
	inline constexpr const TCHAR* MeshVisualizationParameterName = TEXT("MeshVisualization");

	/** Map a mesh visualization mode and piloting state to the MPC scalar value (0 = hidden, 1 = shown). */
	float ResolveMeshVisualizationValue(ECompositeMeshVisualizationMode Mode, bool bIsPilotingCompositeCamera);

	/** Choose a copied display name that does not collide with existing siblings. */
	template<typename T>
	FString MakeUniqueCopiedDisplayName(const FString& SourceName, TArrayView<TObjectPtr<T>> Siblings, const UObject* Exclude)
	{
		FString Candidate = SourceName;
		for (int32 Suffix = 2; ; ++Suffix)
		{
			const bool bTaken = Siblings.ContainsByPredicate([&](const TObjectPtr<T>& Sibling)
			{
				return IsValid(Sibling) && Sibling != Exclude && Sibling->GetDisplayName() == Candidate;
			});
			if (!bTaken)
			{
				return Candidate;
			}
			Candidate = FString::Printf(TEXT("%s %d"), *SourceName, Suffix);
		}
	}

	/** Notify the editor that the actor's layer list changed. */
	void NotifyCompositeLayersChanged(
		ACompositeActor& CompositeActor, FProperty* CompositeLayersProperty, EPropertyChangeType::Type ChangeType);

	/**
	 * Remove the layers at the given indices with a single PreEditChange/PostEditChange on the actor.
	 * Removed layers are moved to the transient package. Invalid and duplicate indices are ignored.
	 * The caller owns the transaction and supplies the actor's CompositeLayers property and array. Returns the number of entries removed.
	 */
	int32 RemoveLayersAtIndices(
		ACompositeActor& CompositeActor, FProperty* CompositeLayersProperty,
		TArray<TObjectPtr<UCompositeLayerBase>>& CompositeLayers, TArray<int32> LayerIndices);

	/**
	 * Add a pass through the owner with a display name unique among its group siblings, and record it in analytics.
	 * The caller owns the transaction and has checked CanAddPass. Returns the owner's index for the new pass.
	 */
	int32 AddUniquelyNamedPass(ICompositePassListOwner& Owner, const UClass* PassClass, int32 GroupIndex, int32 Index);

	/**
	 * Copy passes into the destination list with unique names and editor notifications. An index of -1 appends them.
	 * The caller owns the transaction and supplies valid passes and the destination group.
	 */
	TArray<int32> CopyPasses(
		UCompositeLayerBase& DestinationLayer, FProperty* PassListProperty,
		TArray<TObjectPtr<UCompositePassBase>>& DestinationPasses, const TArray<UCompositePassBase*>& SourcePasses, int32 Index);
}
