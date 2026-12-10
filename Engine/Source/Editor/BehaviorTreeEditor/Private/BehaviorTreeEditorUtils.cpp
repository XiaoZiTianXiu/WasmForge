// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BehaviorTreeEditorUtils.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "BehaviorTree/BehaviorTreeTypes.h"
#include "BehaviorTree/BlackboardAssetProvider.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/BTDecorator.h"
#include "BehaviorTree/ValueOrBBKey.h"
#include "BehaviorTreeDecoratorGraphNode_Decorator.h"
#include "BehaviorTreeEditorDelegates.h"
#include "BehaviorTreeGraphNode_Composite.h"
#include "BehaviorTreeGraphNode_CompositeDecorator.h"
#include "BehaviorTreeGraphNode_Decorator.h"
#include "BehaviorTreeGraphNode_Service.h"
#include "BehaviorTreeGraphNode_Task.h"
#include "EdGraph/EdGraph.h"
#include "HAL/PlatformCrt.h"
#include "Misc/ScopedSlowTask.h"
#include "Templates/Casts.h"
#include "Modules/ModuleManager.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "BehaviorTreeEditorUtils"

namespace UE::BehaviorTreeEditor
{
	namespace Private
	{
		// referencer lookups need the asset registry's discovery complete, as script-driven redirector fixup does
		IAssetRegistry& GetDiscoveredAssetRegistry()
		{
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			if (AssetRegistry.IsGathering())
			{
				if (AssetRegistry.IsSearchAsync() && AssetRegistry.IsSearchAllAssets())
				{
					AssetRegistry.WaitForCompletion();
				}
				else
				{
					AssetRegistry.SearchAllAssets(/*bSynchronousSearch*/ true);
				}
			}
			return AssetRegistry;
		}
	}

	FBlackboardKeysEdit::FBlackboardKeysEdit(UBlackboardData& InBlackboard, const FText& TransactionDescription)
		: FBlackboardKeysEdit(InBlackboard, GET_MEMBER_NAME_CHECKED(UBlackboardData, Keys), TransactionDescription)
	{
	}

	FBlackboardKeysEdit::FBlackboardKeysEdit(UBlackboardData& InBlackboard, FName PropertyName, const FText& TransactionDescription)
		: Transaction(TransactionDescription)
		, Blackboard(InBlackboard)
		, EditedProperty(FindFieldChecked<FProperty>(UBlackboardData::StaticClass(), PropertyName))
	{
		Blackboard.SetFlags(RF_Transactional);
		Blackboard.Modify();
		Blackboard.PreEditChange(EditedProperty);
	}

	FBlackboardKeysEdit::~FBlackboardKeysEdit()
	{
		// no UpdateParentKeys for a Keys edit, as for the editor's own key edits: the key IDs follow from the parent chain, which a Keys
		// edit leaves alone, and the OnUpdateKeys broadcast would let game handlers re-add a removed persistent key
		FPropertyChangedEvent PropertyChangedEvent(EditedProperty, EPropertyChangeType::ValueSet);
		Blackboard.PostEditChangeProperty(PropertyChangedEvent);

		Delegates::OnBlackboardKeyChanged.Broadcast(Blackboard, /*InKey*/ nullptr);
		// the propagation rebuilt the inherited entries of the loaded derived blackboards, which their views and selectors hold
		// collected first so the handlers do not run inside the object iteration
		TArray<UBlackboardData*> LoadedDerived;
		for (TObjectIterator<UBlackboardData> It; It; ++It)
		{
			if (It->IsChildOf(Blackboard))
			{
				LoadedDerived.Add(*It);
			}
		}
		for (UBlackboardData* Derived : LoadedDerived)
		{
			UBlackboardData::OnBlackboardDataChanged.Broadcast(Derived);
			Delegates::OnBlackboardKeyChanged.Broadcast(*Derived, /*InKey*/ nullptr);
		}
	}

	TArray<UBlackboardData*> LoadDerivedBlackboards(const UBlackboardData& Blackboard)
	{
		TArray<UBlackboardData*> Derived;

		// a grandchild references its parent's package, not this one, so walk referencers level by level
		// loading a blackboard is enough, the object iterator below picks it up
		IAssetRegistry& AssetRegistry = Private::GetDiscoveredAssetRegistry();
		TSet<FName> VisitedPackages;
		TArray<FName> PendingPackages = { Blackboard.GetOutermost()->GetFName() };
		// the registry knows saved parents only: the walk resumes from each derived blackboard found in memory, e.g. through an unsaved
		// reparent, until no new one turns up
		while (!PendingPackages.IsEmpty())
		{
			while (!PendingPackages.IsEmpty())
			{
				const FName Package = PendingPackages.Pop();
				if (VisitedPackages.Contains(Package))
				{
					continue;
				}
				VisitedPackages.Add(Package);

				TArray<FName> ReferencerPackages;
				AssetRegistry.GetReferencers(Package, ReferencerPackages
					, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard);
				for (const FName ReferencerPackage : ReferencerPackages)
				{
					TArray<FAssetData> Assets;
					AssetRegistry.GetAssetsByPackageName(ReferencerPackage, Assets);
					for (const FAssetData& Asset : Assets)
					{
						const UClass* AssetClass = Asset.GetClass(EResolveClass::Yes);
						const bool bIsBlackboard = AssetClass && AssetClass->IsChildOf<UBlackboardData>();
						// a blackboard saved with the parent's old path references the redirector left there, not the parent
						const bool bIsRedirector = AssetClass && AssetClass->IsChildOf<UObjectRedirector>();
						if ((bIsBlackboard && Asset.GetAsset()) || bIsRedirector)
						{
							PendingPackages.Add(ReferencerPackage);
						}
					}
				}
			}

			Derived.Reset();
			for (TObjectIterator<UBlackboardData> It; It; ++It)
			{
				if (It->IsChildOf(Blackboard))
				{
					Derived.Add(*It);
					const FName Package = It->GetOutermost()->GetFName();
					if (!VisitedPackages.Contains(Package))
					{
						PendingPackages.Add(Package);
					}
				}
			}
		}

		return Derived;
	}

	TArray<UObject*> LoadBlackboardReferencers(TConstArrayView<const UBlackboardData*> Blackboards, bool bShowProgress)
	{
		IAssetRegistry& AssetRegistry = Private::GetDiscoveredAssetRegistry();
		TArray<FName> ReferencerPackages;
		for (const UBlackboardData* Target : Blackboards)
		{
			TArray<FName> TargetReferencers;
			AssetRegistry.GetReferencers(Target->GetOutermost()->GetFName(), TargetReferencers
				, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard);
			for (const FName Package : TargetReferencers)
			{
				ReferencerPackages.AddUnique(Package);
			}
		}

		TArray<UObject*> Referencers;

		// the registry knows only saved dependencies: an unsaved asset, or one rebound since its last save, is found in memory
		for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
		{
			if (!ClassIt->ImplementsInterface(UBlackboardAssetProvider::StaticClass()))
			{
				continue;
			}
			TArray<UObject*> Instances;
			GetObjectsOfClass(*ClassIt, Instances, /*bIncludeDerivedClasses*/ false);
			for (UObject* Instance : Instances)
			{
				const IBlackboardAssetProvider* Provider = Cast<IBlackboardAssetProvider>(Instance);
				if (Instance->IsAsset() && Provider && Blackboards.Contains(Provider->GetBlackboardAsset()))
				{
					Referencers.AddUnique(Instance);
				}
			}
		}

		if (ReferencerPackages.IsEmpty())
		{
			return Referencers;
		}

		FScopedSlowTask SlowTask(static_cast<float>(ReferencerPackages.Num()), LOCTEXT("UpdatingBehaviorTrees", "Updating behavior trees"));
		if (bShowProgress)
		{
			SlowTask.MakeDialog();
		}
		for (const FName ReferencerPackage : ReferencerPackages)
		{
			SlowTask.EnterProgressFrame(1.0f
				, FText::Format(LOCTEXT("CheckingBehaviorTree", "Key renamed, loading {0}"), FText::FromName(ReferencerPackage)));
			TArray<FAssetData> Assets;
			AssetRegistry.GetAssetsByPackageName(ReferencerPackage, Assets);
			for (const FAssetData& Asset : Assets)
			{
				const UClass* AssetClass = Asset.GetClass(EResolveClass::Yes);
				if (!AssetClass || !AssetClass->ImplementsInterface(UBlackboardAssetProvider::StaticClass()))
				{
					continue;
				}

				UObject* AssetObject = Asset.GetAsset();
				const IBlackboardAssetProvider* Provider = Cast<IBlackboardAssetProvider>(AssetObject);
				if (Provider && Blackboards.Contains(Provider->GetBlackboardAsset()))
				{
					Referencers.AddUnique(AssetObject);
				}
			}
		}

		return Referencers;
	}

	void RenameBlackboardKeyReferences(FName OldName, FName NewName, TArrayView<UObject* const> Referencers)
	{
		for (const UObject* Referencer : Referencers)
		{
			TArray<UObject*> Objects;
			GetObjectsWithOuter(Referencer->GetOutermost(), Objects);
			for (UObject* Object : Objects)
			{
				bool bModified = false;
				const auto ModifyOnce = [Object, &bModified]()
				{
					if (!bModified)
					{
						Object->SetFlags(RF_Transactional);
						Object->Modify();
						bModified = true;
					}
				};
				// the iterator visits the object's own inline data only, not what its object references point at
				for (TPropertyValueIterator<FStructProperty> It(Object->GetClass(), Object); It; ++It)
				{
					const UScriptStruct* Struct = It.Key()->Struct;
					void* Value = const_cast<void*>(It.Value());
					if (Struct == FBlackboardKeySelector::StaticStruct())
					{
						FBlackboardKeySelector* Selector = static_cast<FBlackboardKeySelector*>(Value);
						if (Selector->SelectedKeyName == OldName)
						{
							ModifyOnce();
							Selector->SelectedKeyName = NewName;
						}
						It.SkipRecursiveProperty();
					}
					else if (Struct->IsChildOf(FValueOrBlackboardKeyBase::StaticStruct()))
					{
						FValueOrBlackboardKeyBase* Binding = static_cast<FValueOrBlackboardKeyBase*>(Value);
						if (Binding->GetKey() == OldName)
						{
							ModifyOnce();
							Binding->SetKey(NewName);
						}
						// no skip: a struct binding's FInstancedStruct default can hold selectors of its own
					}
				}
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE

TArray<UObject*> BehaviorTreeEditorUtils::GetSelectionForPropertyEditor(const TSet<UObject*>& InSelection, FPropertySelectionInfo& OutSelectionInfo)
{
	TArray<UObject*> Selection;

	for (UObject* SelectionEntry : InSelection)
	{
		UBehaviorTreeGraphNode_Composite* GraphNode_Composite = Cast<UBehaviorTreeGraphNode_Composite>(SelectionEntry);
		if (GraphNode_Composite)
		{
			Selection.Add(GraphNode_Composite->NodeInstance);
			continue;
		}

		UBehaviorTreeGraphNode_Task* GraphNode_Task = Cast<UBehaviorTreeGraphNode_Task>(SelectionEntry);
		if (GraphNode_Task)
		{
			Selection.Add(GraphNode_Task->NodeInstance);
			continue;
		}

		UBehaviorTreeGraphNode_Decorator* GraphNode_Decorator1 = Cast<UBehaviorTreeGraphNode_Decorator>(SelectionEntry);
		if (GraphNode_Decorator1)
		{
			Selection.Add(GraphNode_Decorator1->NodeInstance);
			OutSelectionInfo.FoundDecorator = Cast<UBTDecorator>(GraphNode_Decorator1->NodeInstance);
			OutSelectionInfo.bInjectedNode = OutSelectionInfo.bInjectedNode || GraphNode_Decorator1->bInjectedNode;
			OutSelectionInfo.bRootLevelNode = GraphNode_Decorator1->bRootLevel;
			continue;
		}

		UBehaviorTreeDecoratorGraphNode_Decorator* GraphNode_Decorator2 = Cast<UBehaviorTreeDecoratorGraphNode_Decorator>(SelectionEntry);
		if (GraphNode_Decorator2)
		{
			Selection.Add(GraphNode_Decorator2->NodeInstance);
			OutSelectionInfo.bInjectedNode = OutSelectionInfo.bInjectedNode || !GraphNode_Decorator2->GetGraph()->bEditable;
			continue;
		}
			
		UBehaviorTreeGraphNode_Service* GraphNode_Service = Cast<UBehaviorTreeGraphNode_Service>(SelectionEntry);
		if (GraphNode_Service)
		{
			Selection.Add(GraphNode_Service->NodeInstance);
			continue;
		}

		UBehaviorTreeGraphNode_CompositeDecorator* GraphNode_CompDecorator = Cast<UBehaviorTreeGraphNode_CompositeDecorator>(SelectionEntry);
		if (GraphNode_CompDecorator)
		{
			OutSelectionInfo.FoundGraphNode_CompDecorator = GraphNode_CompDecorator;
			OutSelectionInfo.bInjectedNode = OutSelectionInfo.bInjectedNode || GraphNode_CompDecorator->bInjectedNode;
			OutSelectionInfo.bRootLevelNode = OutSelectionInfo.bRootLevelNode || GraphNode_CompDecorator->bRootLevel;
		}

		Selection.Add(SelectionEntry);
	}

	return Selection;
}
