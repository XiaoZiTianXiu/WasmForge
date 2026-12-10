// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Internationalization/Text.h"
#include "ScopedTransaction.h"

class FProperty;
class UBlackboardData;
class UBTDecorator;
class UBehaviorTreeGraphNode_CompositeDecorator;
class UObject;

namespace UE::BehaviorTreeEditor
{
	/**
	 * Undoable edit of a blackboard property, Keys unless another is named.
	 * Construction opens the transaction and runs Modify and PreEditChange on the property.
	 * Destruction runs PostEditChangeProperty, which refreshes the asset's key IDs and parent cache after a Parent edit and propagates
	 * either edit to derived blackboards, and notifies the open editors and blackboard selectors of the asset and of its loaded derived
	 * blackboards. A Keys edit does not broadcast UBlackboardData::OnUpdateKeys for the asset itself.
	 * Validate before constructing: there is no way to cancel the edit once it is open.
	 */
	class FBlackboardKeysEdit
	{
	public:
		FBlackboardKeysEdit(UBlackboardData& InBlackboard, const FText& TransactionDescription);
		FBlackboardKeysEdit(UBlackboardData& InBlackboard, FName PropertyName, const FText& TransactionDescription);
		~FBlackboardKeysEdit();

		FBlackboardKeysEdit(const FBlackboardKeysEdit&) = delete;

	private:
		FScopedTransaction Transaction;
		UBlackboardData& Blackboard;
		FProperty* const EditedProperty;
	};

	/**
	 * Blackboards whose parent chain contains Blackboard, at any depth.
	 * Unloaded ones are found through the asset registry (each level's hard referencers that are blackboards, followed through
	 * redirectors, the walk also starting from every derived blackboard found in memory) and loaded;
	 * an asset discovery still in progress is completed first.
	 */
	TArray<UBlackboardData*> LoadDerivedBlackboards(const UBlackboardData& Blackboard);

	/**
	 * The assets bound to any of Blackboards: behavior trees and other IBlackboardAssetProvider implementers.
	 * Loads those the asset registry records as hard referencers of the blackboards' packages, completing an asset discovery still in
	 * progress first, and adds the loaded assets bound to them, which covers ones not yet saved or rebound since their last save.
	 * @param Blackboards The blackboards whose referencers are wanted, e.g. one blackboard and the result of LoadDerivedBlackboards.
	 * @param bShowProgress Open the editor's slow task dialog while loading.
	 * @return The referencers, without duplicates.
	 */
	TArray<UObject*> LoadBlackboardReferencers(TConstArrayView<const UBlackboardData*> Blackboards, bool bShowProgress);

	/**
	 * Points every FBlackboardKeySelector and FValueOrBlackboardKeyBase that selects OldName at NewName, in the objects of the referencers'
	 * packages, at any depth of their reflected structs, containers and FInstancedStruct payloads; values behind object references are not
	 * visited.
	 * Each rewritten object is Modify()'d first.
	 * @param OldName The key name the selectors select today.
	 * @param NewName The key name they select afterwards.
	 * @param Referencers The assets whose packages are searched, as LoadBlackboardReferencers returns them.
	 */
	void RenameBlackboardKeyReferences(FName OldName, FName NewName, TArrayView<UObject* const> Referencers);
}

namespace BehaviorTreeEditorUtils
{
	struct FPropertySelectionInfo
	{
		FPropertySelectionInfo()
			: FoundGraphNode_CompDecorator(nullptr)
			, FoundDecorator(nullptr)
			, bInjectedNode(false)
			, bRootLevelNode(false)
		{
		}

		UBehaviorTreeGraphNode_CompositeDecorator* FoundGraphNode_CompDecorator;
		UBTDecorator* FoundDecorator;
		bool bInjectedNode;
		bool bRootLevelNode;
	};

	/** Given a selection of nodes, return the instances that should be selected be selected for editing in the property panel */
	TArray<UObject*> GetSelectionForPropertyEditor(const TSet<UObject*>& InSelection, FPropertySelectionInfo& OutSelectionInfo);
}
