// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFInstanceVariableData.h"
#include "AnimNextRigVMAsset.h"
#include "Algo/Count.h"
#include "Module/AnimNextModuleInstance.h"
#include "RigVMRuntimeAsset.h"
#include "UAFAssetInstance.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFOutputVariableContext.h"
#include "Variables/StructDataCache.h"
#include "Variables/UAFNativeInputVariables.h"
#include "VariableOverrides.h"
#include "Logging/LogMacros.h"
#include "Variables/UAFVariableOverridesDefs.h"
#include "Logging/StructuredLog.h"
#include "Variables/AnimNextVariableReference.h"
#include "VariableOverridesCollection.h"
#include "Variables/UAFInstanceVariableContainer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFInstanceVariableData)

namespace UE::UAF::Private
{
	// A source the instance references adds its module components to the module.
	// The instance's own asset is skipped, as its components bind on the instance.
	static void AddReferencedSourceComponents(const UObject* InSource, const FUAFAssetInstance& InInstance, const TSharedPtr<FUAFInstanceVariableContainer>& InContainer)
	{
		if (InSource == InInstance.GetAssetObject())
		{
			return;
		}

		if (FAnimNextModuleInstance* RootInstance = const_cast<FUAFAssetInstance&>(InInstance).GetRootInstance())
		{
			// The module re-derives its own sources from the System after a recompile, so only other instances' sources pass their container
			const bool bIsModuleSource = static_cast<const FUAFAssetInstance*>(RootInstance) == &InInstance;
			RootInstance->AddVariableSourceComponents(InSource, bIsModuleSource ? nullptr : InContainer);
		}
	}
}

void FUAFInstanceVariableData::Initialize(const FUAFAssetInstance& InInstance, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, bool bInstanceLocalOwnVariables)
{
	using namespace UE::UAF;

	// Keep registrations alive across reinitialization so matching Outputs migrate.
	TArray<TSharedPtr<UE::UAF::FUAFOutputVariableProviderHandle>> PreviousHandles = MoveTemp(OutputProviderHandles);
	TSharedPtr<UE::UAF::FUAFOutputVariableContext> PreviousContext = OutputContext;
	Reset();
	OutputContext = MoveTemp(PreviousContext);

	OwningInstance = &const_cast<FUAFAssetInstance&>(InInstance);
	RegisterOutputProviders(InInstance);

	// Add the primary asset's variables
	AddVariablesContainer(InInstance.GetAsset<UUAFRigVMAsset>(), InInstance, InOverrides, bInstanceLocalOwnVariables);

	auto AddVariablesVisitor = [&](const UObject* InReferencedVariableSource)
	{
		AddVariablesContainer(InReferencedVariableSource, InInstance, InOverrides);

		// Always continue
		return true;
	};

	InInstance.GetAsset<UUAFRigVMAsset>()->VisitReferencedVariableSources(AddVariablesVisitor);

	// Now any overrides we havent already added
	if (InOverrides.IsValid())
	{
		for (int32 OverrideIndex = 0; OverrideIndex < InOverrides->Collection.Num(); ++OverrideIndex)
		{
			const FVariableOverrides& Override = InOverrides->Collection[OverrideIndex];
			if (Override.AssetOrStructData.IsType<FVariableOverrides::FStructType>())
			{
				const UScriptStruct* Struct = Override.AssetOrStructData.Get<FVariableOverrides::FStructType>();
				if (UE::UAF::IsNativeInputVariablesStruct(Struct))
				{
					// Input structs have no container to hold per-instance values
					if (!Override.Overrides.IsEmpty())
					{
						UE_LOGF(LogAnimation, Error, "Variables of Input struct '%ls' cannot be overridden per instance; only Internal/Local storage accepts overrides.", *Struct->GetName());
					}
					continue;
				}
				if (AllSharedVariableContainersMap.Contains(Struct))
				{
					continue;
				}

				TSharedPtr<FUAFInstanceVariableContainer> NewVariables = MakeShared<FUAFInstanceVariableContainer>(InInstance, Struct, InOverrides, OverrideIndex);
				OwnedVariableContainers.Add(NewVariables.ToSharedRef());
				const int32 ReferencedAssetIndex = AllSharedVariableContainers.Emplace(NewVariables);
				// NOTE: not adding to InternalSharedVariableContainers, as these arent needed for running the graph
				AllSharedVariableContainersMap.Add(Struct, ReferencedAssetIndex);
				NumAllVariables += NewVariables->NumVariables;
			}
			else if(Override.AssetOrStructData.IsType<FVariableOverrides::FAssetType>())
			{
				const UUAFRigVMAsset* Asset = Override.AssetOrStructData.Get<FVariableOverrides::FAssetType>();
				if (AllSharedVariableContainersMap.Contains(Asset))
				{
					continue;
				}

				TSharedPtr<FUAFInstanceVariableContainer> NewVariables = MakeShared<FUAFInstanceVariableContainer>(InInstance, Asset, InOverrides, OverrideIndex);
				OwnedVariableContainers.Add(NewVariables.ToSharedRef());
				const int32 ReferencedAssetIndex = AllSharedVariableContainers.Emplace(NewVariables);
				// NOTE: not adding to InternalSharedVariableContainers, as these arent needed for running the graph
				AllSharedVariableContainersMap.Add(Asset, ReferencedAssetIndex);
				NumAllVariables += NewVariables->NumVariables;
				UE::UAF::Private::AddReferencedSourceComponents(Asset, InInstance, NewVariables);
			}
			else if (Override.AssetOrStructData.IsType<FVariableOverrides::FRigVMAssetType>())
			{
				FVariableOverrides::FRigVMAssetType RigVMAsset = Override.AssetOrStructData.Get<FVariableOverrides::FRigVMAssetType>();
				if (AllSharedVariableContainersMap.Contains(RigVMAsset.GetObject()))
				{
					continue;
				}

				if (RigVMAsset.GetInterface() == nullptr)
				{
					continue;
				}

				TSharedPtr<FUAFInstanceVariableContainer> NewVariables = MakeShared<FUAFInstanceVariableContainer>(InInstance, RigVMAsset.GetInterface(), InOverrides, OverrideIndex);
				OwnedVariableContainers.Add(NewVariables.ToSharedRef());
				const int32 ReferencedAssetIndex = AllSharedVariableContainers.Emplace(NewVariables);
				// NOTE: not adding to InternalSharedVariableContainers, as these arent needed for running the graph
				AllSharedVariableContainersMap.Add(RigVMAsset.GetObject(), ReferencedAssetIndex);
				NumAllVariables += NewVariables->NumVariables;
			}
		}
	}

	ResolveOverrides();

#if WITH_EDITOR
	bHasBeenInitialized = true;
#endif
}

void FUAFInstanceVariableData::AddVariablesContainer(const UObject* InAsset, const FUAFAssetInstance& InInstance, const TSharedPtr<const UE::UAF::FVariableOverridesCollection>& InOverrides, bool bInstanceLocal)
{
	using namespace UE::UAF;

	// An Input struct's members live in the input variable context, so it gets no container
	if (IsNativeInputVariablesStruct(Cast<UScriptStruct>(InAsset)))
	{
		return;
	}

	TSharedPtr<FUAFInstanceVariableContainer> NewVariables;

	// First check to see we have an override
	if(InOverrides.IsValid())
	{
		for (int32 OverrideIndex = 0; OverrideIndex < InOverrides->Collection.Num(); ++OverrideIndex)
		{
			const FVariableOverrides& Override = InOverrides->Collection[OverrideIndex];
			if (Override.IsOverrideFor(InAsset))
			{
				NewVariables = MakeShared<FUAFInstanceVariableContainer>(InInstance, InAsset, InOverrides, OverrideIndex);
				OwnedVariableContainers.Add(NewVariables.ToSharedRef());
				break;
			}
		}
	}

	// Share an ancestor's container when one exists. A host allocated with overrides
	// (e.g. RunGraph's Override Variables) holds the override container for this source,
	// and a locally created container would shadow it during resolution.
	// Instance-local sources (e.g. an Anim Tree's own variables) skip sharing so each
	// instance of the asset holds its own copy.
	if (!NewVariables.IsValid() && !bInstanceLocal)
	{
		const FUAFAssetInstance* CurrentHostInstance = InInstance.GetHost();
		while (CurrentHostInstance)
		{
			if (const int32* SetIndexPtr = CurrentHostInstance->Variables.AllSharedVariableContainersMap.Find(InAsset))
			{
				NewVariables = CurrentHostInstance->Variables.AllSharedVariableContainers[*SetIndexPtr].Pin();
				break;
			}
			CurrentHostInstance = CurrentHostInstance->GetHost();
		}
	}

	// Reuse (or create) the module-wide shared container for this source. The instance
	// co-owns the container.
	if (!NewVariables.IsValid() && !bInstanceLocal)
	{
		// GetRootInstance only walks the host chain; the instance is not mutated
		if (FAnimNextModuleInstance* RootInstance = const_cast<FUAFAssetInstance&>(InInstance).GetRootInstance())
		{
			NewVariables = RootInstance->GetInternalVariableRegistry().GetOrCreateContainer(InAsset, InInstance);
			OwnedVariableContainers.Add(NewVariables.ToSharedRef());
		}
	}

	// Instance-local, or no module root (headless instances, tests): create a container this instance owns alone
	if (!NewVariables.IsValid())
	{
		NewVariables = MakeShared<FUAFInstanceVariableContainer>(InInstance, InAsset);
		OwnedVariableContainers.Add(NewVariables.ToSharedRef());
	}

	const int32 ReferencedAssetIndex = AllSharedVariableContainers.Emplace(NewVariables);
	InternalSharedVariableContainers.Add(NewVariables);
	AllSharedVariableContainersMap.Add(InAsset, ReferencedAssetIndex);
	NumAllVariables += NewVariables->NumVariables;
	NumInternalVariables += NewVariables->NumVariables;

	// Each referenced variable source passes here, including a source a child instance adds at runtime.
	// Override-only sources in Initialize add their components there.
	UE::UAF::Private::AddReferencedSourceComponents(InAsset, InInstance, NewVariables);
}

void FUAFInstanceVariableData::RegisterOutputProviders(const FUAFAssetInstance& InInstance)
{
	if (FAnimNextModuleInstance* Root = const_cast<FUAFAssetInstance&>(InInstance).GetRootInstance())
	{
		OutputContext = Root->GetOutputVariableContext();
	}
	else if (const FUAFAssetInstance* Host = InInstance.GetHost())
	{
		OutputContext = Host->Variables.OutputContext;
	}
	if (!OutputContext)
	{
		OutputContext = UE::UAF::FUAFOutputVariableContext::Create();
	}
	TArray<TSharedPtr<UE::UAF::FUAFOutputVariableProviderHandle>> PreviousHandles = MoveTemp(OutputProviderHandles);
	auto Register = [this](const UObject* Source)
	{
		if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(Source))
		{
			if (TSharedPtr<UE::UAF::FUAFOutputVariableProviderHandle> Handle = OutputContext->RegisterVariables(Asset))
			{
				OutputProviderHandles.Add(MoveTemp(Handle));
			}
		}
		return true;
	};
	Register(InInstance.GetAsset<UUAFRigVMAsset>());
	InInstance.GetAsset<UUAFRigVMAsset>()->VisitReferencedVariableSources(Register);
}

void FUAFInstanceVariableData::Reset()
{
	OutputProviderHandles.Reset();
	OutputContext.Reset();
	OwningInstance = nullptr;
	OwnedVariableContainers.Reset();
	InternalSharedVariableContainers.Reset();
	AllSharedVariableContainers.Reset();
	AllSharedVariableContainersMap.Reset();
	NumAllVariables = 0;
	NumInternalVariables = 0;
}

#if WITH_EDITOR
void FUAFInstanceVariableData::Migrate(const FUAFAssetInstance& InInstance)
{
	// Higher level logic needs to check to see if we have already been initialized, as overrides need to be cached first
	check(bHasBeenInitialized);
	RegisterOutputProviders(InInstance);

	const UUAFRigVMAsset* InstanceAsset = InInstance.GetAsset<UUAFRigVMAsset>();
	TConstArrayView<TObjectPtr<const UUAFRigVMAsset>> ReferencedVariableAssets = InstanceAsset->GetReferencedVariableAssets();
	TConstArrayView<TObjectPtr<const UScriptStruct>> ReferencedVariableStructs = InstanceAsset->GetReferencedVariableStructs();
	TConstArrayView<TScriptInterface<const IRigVMRuntimeAssetInterface>> ReferencedVariableRigVMAssets = InstanceAsset->GetReferencedVariableRigVMAssets();

	// Referenced assets + struct + self-container. Input structs have no container.
	const int32 NumContainerStructs = Algo::CountIf(ReferencedVariableStructs, [](const UScriptStruct* InStruct) { return !UE::UAF::IsNativeInputVariablesStruct(InStruct); });
	const int32 NumExpectedContainers = ReferencedVariableAssets.Num() + NumContainerStructs + ReferencedVariableRigVMAssets.Num() + 1;
	const int32 NumExistingContainers = AllSharedVariableContainersMap.Num();

		// Verify the number of containers, new ones might have been added or existing ones removed
	const bool bMissingContainers = NumExpectedContainers > NumExistingContainers;
	const bool bOutOfDataContainers = NumExistingContainers > NumExpectedContainers;

	// @TODO: Also remove manual iteration below
	if (bMissingContainers)
	{
		// Referenced asset variables
		for (const UUAFRigVMAsset* ReferencedAsset : ReferencedVariableAssets)
		{
			const bool bHasVariableContainerForAsset = OwnedVariableContainers.ContainsByPredicate([ReferencedAsset](const TSharedRef<FUAFInstanceVariableContainer>& Container)
			{
				if (const FUAFInstanceVariableContainer::FAssetType* VariantPtr = Container->AssetOrStructData.TryGet<TObjectPtr<const UUAFRigVMAsset>>())
				{
					return (*VariantPtr) == ReferencedAsset;
				}
				return false;
			});
		
			if (!bHasVariableContainerForAsset)
			{
				AddVariablesContainer(ReferencedAsset, InInstance, nullptr);
			}
		}

		// Referenced struct variables
		for (const UScriptStruct* Struct : ReferencedVariableStructs)
		{
			const bool bHasVariableContainerForStruct = OwnedVariableContainers.ContainsByPredicate([Struct](const TSharedRef<FUAFInstanceVariableContainer>& Container)
			{
				if (const FUAFInstanceVariableContainer::FStructType* VariantPtr = Container->AssetOrStructData.TryGet<FUAFInstanceVariableContainer::FStructType>())
				{
					return (*VariantPtr) == Struct;
				}
				return false;
			});

			if (!bHasVariableContainerForStruct)
			{
				AddVariablesContainer(Struct, InInstance, nullptr);
			}
		}

		// Referenced IRigVMRuntimeAsset variables
		for (TScriptInterface<const IRigVMRuntimeAssetInterface> ReferencedRigVMAsset : ReferencedVariableRigVMAssets)
		{
			const bool bHasVariableContainerForAsset = OwnedVariableContainers.ContainsByPredicate([ReferencedRigVMAsset](const TSharedRef<FUAFInstanceVariableContainer>& Container)
			{
				if (const FUAFInstanceVariableContainer::FRigVMAssetType* VariantPtr = Container->AssetOrStructData.TryGet<FUAFInstanceVariableContainer::FRigVMAssetType>())
				{
					return (*VariantPtr) == ReferencedRigVMAsset;
				}
				return false;
			});
		
			if (!bHasVariableContainerForAsset)
			{
				AddVariablesContainer(ReferencedRigVMAsset.GetObject(), InInstance, nullptr);
			}
		}
	}
	else if (bOutOfDataContainers)
	{		
		for (int32 Index = 0; Index < AllSharedVariableContainers.Num(); ++Index)
		{
			const TWeakPtr<FUAFInstanceVariableContainer>& WeakContainer = AllSharedVariableContainers[Index];
			if (TSharedPtr<FUAFInstanceVariableContainer> SharedVariableContainer = WeakContainer.Pin())
			{
				const UObject* Object = nullptr;
				switch (SharedVariableContainer->AssetOrStructData.GetIndex())
				{
				case FUAFInstanceVariableContainer::FAssetOrStructType::IndexOfType<FUAFInstanceVariableContainer::FAssetType>():
					Object = SharedVariableContainer->AssetOrStructData.Get<FUAFInstanceVariableContainer::FAssetType>();
					break;
				case FUAFInstanceVariableContainer::FAssetOrStructType::IndexOfType<FUAFInstanceVariableContainer::FStructType>():
					Object = SharedVariableContainer->AssetOrStructData.Get<FUAFInstanceVariableContainer::FStructType>();
					break;
				case FUAFInstanceVariableContainer::FAssetOrStructType::IndexOfType<FUAFInstanceVariableContainer::FRigVMAssetType>():
					Object = SharedVariableContainer->AssetOrStructData.Get<FUAFInstanceVariableContainer::FRigVMAssetType>().GetObject();
					break;
				default:
					checkNoEntry()
					break;
				}

				// Referenced shared asset, or object corresponds to the instanced asset
				const bool bIsAssetEntry = ReferencedVariableAssets.Contains(Object) || InstanceAsset == Object;
				const bool bIsStructEntry = ReferencedVariableStructs.Contains(Object);
				const bool bIsRigVMEntry = ReferencedVariableRigVMAssets.Contains(Object);

				// Remove variable containers for asset/struct which are no longer referenced/part of this instance
				if (!bIsAssetEntry && !bIsStructEntry && !bIsRigVMEntry)
				{
					AllSharedVariableContainers.RemoveAtSwap(Index);

					OwnedVariableContainers.Remove(SharedVariableContainer.ToSharedRef());
					InternalSharedVariableContainers.Remove(WeakContainer);
					
					--Index;
				}
			}
		}
	}

	// Only migrate required/valid containers
	for (TSharedRef<FUAFInstanceVariableContainer>& OwnedVariableContainer : OwnedVariableContainers)
	{
		OwnedVariableContainer->Migrate();
	}

	NumAllVariables = 0;
	NumInternalVariables = 0;
	AllSharedVariableContainersMap.Reset();

	int32 ContainerIndex = 0;
	for (TWeakPtr<FUAFInstanceVariableContainer>& WeakSharedVariableContainer : AllSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> SharedVariableContainer = WeakSharedVariableContainer.Pin();
		check(SharedVariableContainer.IsValid());

		NumAllVariables += SharedVariableContainer->NumVariables;

		const UObject* Object = nullptr;
		switch (SharedVariableContainer->AssetOrStructData.GetIndex())
		{
		case FUAFInstanceVariableContainer::FAssetOrStructType::IndexOfType<FUAFInstanceVariableContainer::FAssetType>():
			Object = SharedVariableContainer->AssetOrStructData.Get<FUAFInstanceVariableContainer::FAssetType>();
			break;
		case FUAFInstanceVariableContainer::FAssetOrStructType::IndexOfType<FUAFInstanceVariableContainer::FStructType>():
			Object = SharedVariableContainer->AssetOrStructData.Get<FUAFInstanceVariableContainer::FStructType>();
			break;
		case FUAFInstanceVariableContainer::FAssetOrStructType::IndexOfType<FUAFInstanceVariableContainer::FRigVMAssetType>():
			Object = SharedVariableContainer->AssetOrStructData.Get<FUAFInstanceVariableContainer::FRigVMAssetType>().GetObject();
			break;
		default:
			checkNoEntry()
			break;
		}

		AllSharedVariableContainersMap.Add(Object, ContainerIndex++);
	}


	for (TWeakPtr<FUAFInstanceVariableContainer>& WeakInternalSharedVariableContainer : InternalSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> InternalSharedVariableContainer = WeakInternalSharedVariableContainer.Pin();
		check(InternalSharedVariableContainer.IsValid());
		
		NumInternalVariables += InternalSharedVariableContainer->NumVariables;
	}
}
#endif

void FUAFInstanceVariableData::ResolveOverrides()
{
	for (TSharedRef<FUAFInstanceVariableContainer>& OwnedVariableContainer : OwnedVariableContainers)
	{
		OwnedVariableContainer->ResolveOverrides();
	}
}

namespace UE::UAF::Private
{

// Struct and RigVM-interface sources carry no scope metadata and are treated as Internal
static EUAFVariableScope GetContainerVariableScope(const FUAFInstanceVariableContainer& InContainer, FName InVariableName)
{
	if (const UUAFRigVMAsset* SourceAsset = Cast<UUAFRigVMAsset>(InContainer.GetSourceObject()))
	{
		return SourceAsset->GetVariableScope(InVariableName);
	}
	return EUAFVariableScope::Internal;
}

} // namespace UE::UAF::Private

bool FUAFInstanceVariableData::ResolveLocalSlot(const FAnimNextVariableReference& InVariable, FResolvedContainerSlot& OutSlot) const
{
	using namespace UE::UAF;

	// Programmatic variable names are never resolvable through references
	if (IsInternalVariableName(InVariable.GetName()))
	{
		return false;
	}

	// This instance holds containers for its own asset AND its referenced sources, so a
	// container hit alone is not enough. A Local variable only resolves when the
	// matched container is this instance's own asset.
	const UObject* OwnAsset = OwningInstance != nullptr ? OwningInstance->Asset.Get() : nullptr;
	auto AcceptScope = [OwnAsset](const FUAFInstanceVariableContainer& InContainer, EUAFVariableScope InScope)
	{
		return IsCrossAssetVisible(InScope) || InContainer.GetSourceObject() == OwnAsset;
	};

	if (InVariable.GetObject() != nullptr)
	{
		const int32* ContainerIndex = AllSharedVariableContainersMap.Find(InVariable.GetObject());
		if (ContainerIndex == nullptr)
		{
			return false;
		}

		TSharedPtr<FUAFInstanceVariableContainer> PinnedContainer = AllSharedVariableContainers[*ContainerIndex].Pin();
		check(PinnedContainer.IsValid());

		// Asset-sourced containers share the asset's compiled bag layout, so the
		// asset-cached name index applies to every instance and override container.
		// Fall back to a container scan when the cache is absent (assets that skipped
		// PostLoad/compilation, e.g. hand-built test data).
		int32 VariableIndex = INDEX_NONE;
		if (const UUAFRigVMAsset* SourceAsset = Cast<UUAFRigVMAsset>(InVariable.GetObject()))
		{
			VariableIndex = SourceAsset->GetVariableIndexByName(InVariable.GetName());
		}
		if (VariableIndex == INDEX_NONE)
		{
			VariableIndex = PinnedContainer->FindVariableIndex(InVariable.GetName());
		}

		if (VariableIndex == INDEX_NONE)
		{
			return false;
		}

		const EUAFVariableScope Scope = Private::GetContainerVariableScope(*PinnedContainer, InVariable.GetName());
		if (!AcceptScope(*PinnedContainer, Scope))
		{
			return false;
		}

		OutSlot.Container = PinnedContainer.Get();
		OutSlot.VariableIndex = VariableIndex;
		OutSlot.Scope = Scope;
		return true;
	}

	// Name-only references: search this instance's containers in order, first hit wins
	for (const TWeakPtr<FUAFInstanceVariableContainer>& WeakContainer : AllSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> PinnedContainer = WeakContainer.Pin();
		check(PinnedContainer.IsValid());

		const int32 VariableIndex = PinnedContainer->FindVariableIndex(InVariable.GetName());
		if (VariableIndex != INDEX_NONE)
		{
			const EUAFVariableScope Scope = Private::GetContainerVariableScope(*PinnedContainer, InVariable.GetName());
			if (!AcceptScope(*PinnedContainer, Scope))
			{
				continue;
			}

			OutSlot.Container = PinnedContainer.Get();
			OutSlot.VariableIndex = VariableIndex;
			OutSlot.Scope = Scope;
			return true;
		}
	}

	return false;
}

bool FUAFInstanceVariableData::ResolveContainerSlot(const FAnimNextVariableReference& InVariable, FResolvedContainerSlot& OutSlot) const
{
	using namespace UE::UAF;

	// 1. This instance's own containers: own asset, referenced sources and overrides.
	// Local scope is visible here - the variable's defining asset is in our domain.
	if (ResolveLocalSlot(InVariable, OutSlot))
	{
		return true;
	}

	// Cross-asset resolution below requires the full reference; name-only references
	// resolve against this instance's domain only
	if (InVariable.GetObject() == nullptr || OwningInstance == nullptr)
	{
		return false;
	}

	// 2. Ancestor instances (nearest wins). Only cross-asset-visible scopes resolve;
	// a Local hit means the variable exists but is invisible outside its asset.
	for (const FUAFAssetInstance* Ancestor = OwningInstance->GetHost(); Ancestor != nullptr; Ancestor = Ancestor->GetHost())
	{
		FResolvedContainerSlot AncestorSlot;
		if (Ancestor->Variables.ResolveLocalSlot(InVariable, AncestorSlot))
		{
			if (!IsCrossAssetVisible(AncestorSlot.Scope))
			{
				// Scope is a property of the defining asset; no other location can
				// resolve this variable with wider visibility
				return false;
			}

			OutSlot = AncestorSlot;
			return true;
		}
	}

	// 3. The module-wide shared container registry: cross-asset Internal variables of
	// sources registered anywhere in this module, static visibility not required
	if (FAnimNextModuleInstance* RootInstance = OwningInstance->GetRootInstance())
	{
		if (TSharedPtr<FUAFInstanceVariableContainer> RegistryContainer = RootInstance->GetInternalVariableRegistry().FindContainer(InVariable.GetObject()))
		{
			const int32 VariableIndex = RegistryContainer->FindVariableIndex(InVariable.GetName());
			if (VariableIndex != INDEX_NONE)
			{
				const EUAFVariableScope Scope = Private::GetContainerVariableScope(*RegistryContainer, InVariable.GetName());
				if (!IsCrossAssetVisible(Scope))
				{
					return false;
				}

				OutSlot.Container = RegistryContainer.Get();
				OutSlot.VariableIndex = VariableIndex;
				OutSlot.Scope = Scope;
				return true;
			}
		}
	}

	return false;
}

bool FUAFInstanceVariableData::IsInputDomainVariable(const FAnimNextVariableReference& InVariable)
{
	if (const UScriptStruct* ProviderStruct = Cast<UScriptStruct>(InVariable.GetObject()))
	{
		return UE::UAF::FStructDataCache::GetStructInfo(ProviderStruct)->GetVariableScope(InVariable.GetName()) == EUAFVariableScope::Input;
	}

	const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InVariable.GetObject());
	if (ProviderAsset == nullptr)
	{
		return false;
	}

	// Check System input variables
	const UPropertyBag* InputBagStruct = ProviderAsset->GetInputVariableDefaults().GetPropertyBagStruct();
	if (InputBagStruct != nullptr && InputBagStruct->FindPropertyDescByName(InVariable.GetName()) != nullptr)
	{
		return true;
	}

	// Otherwise check the input variables of referenced assets
	const UPropertyBag* ReferencedInputBagStruct = ProviderAsset->GetReferencedInputVariableDefaults().GetPropertyBagStruct();
	if (ReferencedInputBagStruct != nullptr && ReferencedInputBagStruct->FindPropertyDescByName(InVariable.GetName()) != nullptr)
	{
		return true;
	}

	return false;
}

bool FUAFInstanceVariableData::IsOutputDomainVariable(const FAnimNextVariableReference& InVariable)
{
	if (const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InVariable.GetObject()))
	{
		return ProviderAsset->GetOutputVariableDefaults().FindPropertyDescByName(InVariable.GetName()) != nullptr;
	}
	return false;
}

EPropertyBagResult FUAFInstanceVariableData::GetInputVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutResult, const FProperty* InDestProperty) const
{
	using namespace UE::UAF;

	if (!IsInputDomainVariable(InVariable))
	{
		return EPropertyBagResult::PropertyNotFound;
	}

	if (OwningInstance != nullptr)
	{
		if (FAnimNextModuleInstance* RootInstance = OwningInstance->GetRootInstance())
		{
			if (TSharedPtr<FUAFInputVariableContext> InputContext = RootInstance->GetInputVariableContext())
			{
				return InputContext->ReadLiveVariable(InVariable, InType, OutResult, InDestProperty);
			}
		}
	}

	// No module root, so nothing can have written the variable and the provider default
	// is the correct value. An asset declares it either in the system's own input bag
	// or in the referenced providers' bag, check both. Found in neither = stale reference.
	TArray<const FInstancedPropertyBag*, TInlineAllocator<2>> Candidates;
	if (const UUAFRigVMAsset* ProviderAsset = Cast<UUAFRigVMAsset>(InVariable.GetObject()))
	{
		Candidates = { &ProviderAsset->GetInputVariableDefaults(), &ProviderAsset->GetReferencedInputVariableDefaults() };
	}
	else if (const FInstancedPropertyBag* ProviderDefaults = FUAFInputVariableContext::GetProviderInputDefaults(InVariable.GetObject()))
	{
		Candidates.Add(ProviderDefaults);
	}

	const FInstancedPropertyBag* InputDefaults = nullptr;
	int32 VariableIndex = INDEX_NONE;
	for (const FInstancedPropertyBag* Candidate : Candidates)
	{
		if (const UPropertyBag* Struct = Candidate->GetPropertyBagStruct())
		{
			VariableIndex = Struct->GetPropertyDescs().IndexOfByPredicate(
				[&InVariable](const FPropertyBagPropertyDesc& InDesc){ return InDesc.Name == InVariable.GetName(); });
			if (VariableIndex != INDEX_NONE)
			{
				InputDefaults = Candidate;
				break;
			}
		}
	}

	if (InputDefaults == nullptr)
	{
		return EPropertyBagResult::PropertyNotFound;
	}

	const FPropertyBagPropertyDesc& Desc = InputDefaults->GetPropertyBagStruct()->GetPropertyDescs()[VariableIndex];
	if (FAnimNextParamType::FromPropertyBagPropertyDesc(Desc) != InType)
	{
		return EPropertyBagResult::TypeMismatch;
	}

	const uint8* SrcMemory = Desc.CachedProperty->ContainerPtrToValuePtr<uint8>(InputDefaults->GetValue().GetMemory());
	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Desc.CachedProperty))
	{
		// A destination bool can be a bitfield sharing its byte, so write through it when given
		if (const FBoolProperty* DestBoolProperty = CastField<FBoolProperty>(InDestProperty))
		{
			DestBoolProperty->SetPropertyValue(OutResult.GetData(), BoolProperty->GetPropertyValue(SrcMemory));
		}
		else
		{
			*reinterpret_cast<bool*>(OutResult.GetData()) = BoolProperty->GetPropertyValue(SrcMemory);
		}
	}
	else
	{
		Desc.CachedProperty->CopyCompleteValue(OutResult.GetData(), SrcMemory);
	}
	return EPropertyBagResult::Success;
}

EPropertyBagResult FUAFInstanceVariableData::GetVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8> OutResult, const FProperty* InDestProperty) const
{
	using namespace UE::UAF;

	FResolvedContainerSlot Slot;
	if (ResolveContainerSlot(InVariable, Slot))
	{
		return Slot.Container->GetVariable(Slot.VariableIndex, InType, OutResult, InDestProperty);
	}

	if (IsOutputDomainVariable(InVariable))
	{
		return GetOutputVariable(InVariable, InType, OutResult, InDestProperty);
	}

	// Input-scope variables never live in containers; read through the root context
	return GetInputVariable(ResolveNameOnlyInputVariable(InVariable), InType, OutResult, InDestProperty);
}

FAnimNextVariableReference FUAFInstanceVariableData::ResolveNameOnlyInputVariable(const FAnimNextVariableReference& InVariable) const
{
	using namespace UE::UAF;

	if (InVariable.IsNone() || OwningInstance == nullptr)
	{
		return InVariable;
	}

	// A reference that already resolves is left untouched. Only references that resolve
	// nowhere get requalified, so a working reference can never be hijacked by a
	// same-named variable on another provider.
	if (InVariable.GetObject() != nullptr && IsInputDomainVariable(InVariable))
	{
		return InVariable;
	}
	if (IsOutputDomainVariable(InVariable))
	{
		// A valid Output reference is not an unresolved legacy Input. In particular,
		// privileged module tasks must not redirect its writes to a same-named Input.
		return InVariable;
	}

	FResolvedContainerSlot Slot;
	if (ResolveContainerSlot(InVariable, Slot))
	{
		return InVariable;
	}

	// The rest are bare names (legacy content) and stale references (e.g. picked before
	// the system asset was swapped); qualify them by name against the registered providers
	if (FAnimNextModuleInstance* RootInstance = OwningInstance->GetRootInstance())
	{
		if (TSharedPtr<FUAFInputVariableContext> InputContext = RootInstance->GetInputVariableContext())
		{
			if (const UObject* Provider = InputContext->FindProviderByName(InVariable.GetName()))
			{
				return FAnimNextVariableReference::FromName(InVariable.GetName(), Provider);
			}
		}
	}

	return InVariable;
}

EPropertyBagResult FUAFInstanceVariableData::WriteInputVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const
{
	using namespace UE::UAF;

	if (!IsInputDomainVariable(InVariable))
	{
		return EPropertyBagResult::PropertyNotFound;
	}

	if (OwningInstance != nullptr)
	{
		if (FAnimNextModuleInstance* RootInstance = OwningInstance->GetRootInstance())
		{
			if (TSharedPtr<FUAFInputVariableContext> InputContext = RootInstance->GetInputVariableContext())
			{
				return InputContext->WriteVariable(InVariable, InType, InFunction);
			}
		}
	}

	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FUAFInstanceVariableData::SetInputVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue) const
{
	using namespace UE::UAF;

	if (!IsInputDomainVariable(InVariable))
	{
		return EPropertyBagResult::PropertyNotFound;
	}

	if (OwningInstance != nullptr)
	{
		if (FAnimNextModuleInstance* RootInstance = OwningInstance->GetRootInstance())
		{
			if (TSharedPtr<FUAFInputVariableContext> InputContext = RootInstance->GetInputVariableContext())
			{
				return InputContext->SetVariable(InVariable, InType, InNewValue);
			}
		}
	}

	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FUAFInstanceVariableData::GetOutputVariable(
	const FAnimNextVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TArrayView<uint8> OutResult,
	const FProperty* InDestProperty) const
{
	if (!IsOutputDomainVariable(InVariable) || !OutputContext)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return OutputContext->ReadLiveVariable(InVariable, InType, OutResult, InDestProperty);
}

EPropertyBagResult FUAFInstanceVariableData::AccessOutputVariable(
	const FAnimNextVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TArrayView<uint8>& OutResult) const
{
	EPropertyBagResult TypeResult = EPropertyBagResult::TypeMismatch;
	const EPropertyBagResult AccessResult = AccessOutputVariableProperty(
		InVariable, [&InType, &OutResult, &TypeResult](const FProperty* Property, TArrayView<uint8> Memory)
		{
			if (FAnimNextParamType::FromProperty(Property) == InType)
			{
				OutResult = Memory;
				TypeResult = EPropertyBagResult::Success;
			}
		});
	return AccessResult == EPropertyBagResult::Success ? TypeResult : AccessResult;
}

EPropertyBagResult FUAFInstanceVariableData::SetOutputVariable(
	const FAnimNextVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TConstArrayView<uint8> InNewValue) const
{
	if (!IsOutputDomainVariable(InVariable) || !OutputContext)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return OutputContext->SetVariable(InVariable, InType, InNewValue);
}

EPropertyBagResult FUAFInstanceVariableData::AccessOutputVariableProperty(
	const FAnimNextVariableReference& InVariable,
	TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction) const
{
	if (!IsOutputDomainVariable(InVariable) || !OutputContext)
	{
		return EPropertyBagResult::PropertyNotFound;
	}
	return OutputContext->AccessVariableProperty(InVariable, InFunction);
}

EPropertyBagResult FUAFInstanceVariableData::AccessInternalVariable(
	const FAnimNextVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TArrayView<uint8>& OutResult) const
{
	FResolvedContainerSlot Slot;
	if (ResolveContainerSlot(InVariable, Slot))
	{
		return Slot.Container->AccessVariable(Slot.VariableIndex, InType, OutResult);
	}

	if (IsInputDomainVariable(InVariable) || IsOutputDomainVariable(InVariable))
	{
		UE_LOGF(LogAnimation, Warning,
			"AccessInternalVariable: '%ls' is an Input or Output variable; only Internal/Local storage is accessible.",
			*InVariable.GetName().ToString());
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FUAFInstanceVariableData::AccessVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TArrayView<uint8>& OutResult) const
{
	using namespace UE::UAF;

	FResolvedContainerSlot Slot;
	if (ResolveContainerSlot(InVariable, Slot))
	{
		return Slot.Container->AccessVariable(Slot.VariableIndex, InType, OutResult);
	}

	if (IsOutputDomainVariable(InVariable))
	{
		return AccessOutputVariable(InVariable, InType, OutResult);
	}

	// Input storage is read-only inside UAF, and direct memory access would hand out a
	// mutable view into it; use GetVariable to read Input values
	if (IsInputDomainVariable(InVariable))
	{
		UE_LOGFMT(LogAnimation, Warning, "AccessVariable: '{0}' is an Input variable and cannot be accessed for writing from inside UAF", InVariable.GetName());
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FUAFInstanceVariableData::SetVariable(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue) const
{
	using namespace UE::UAF;

	FResolvedContainerSlot Slot;
	if (ResolveContainerSlot(InVariable, Slot))
	{
		return Slot.Container->SetVariable(Slot.VariableIndex, InType, InNewValue);
	}

	if (IsOutputDomainVariable(InVariable))
	{
		return SetOutputVariable(InVariable, InType, InNewValue);
	}

	// Input variables are written only from outside UAF (the component API).
	// Name-only references are qualified first so the rejection is loud instead of a
	// silent miss.
	if (IsInputDomainVariable(ResolveNameOnlyInputVariable(InVariable)))
	{
		UE_LOGFMT(LogAnimation, Warning, "SetVariable: '{0}' is an Input variable and cannot be written from inside UAF", InVariable.GetName());
	}
	return EPropertyBagResult::PropertyNotFound;
}

#if UAF_VARIABLE_OVERRIDES_ENABLED
EPropertyBagResult FUAFInstanceVariableData::DebugSetVariableAnyScope(const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InNewValue) const
{
	using namespace UE::UAF;

	FResolvedContainerSlot Slot;
	if (ResolveContainerSlot(InVariable, Slot))
	{
		return Slot.Container->SetVariable(Slot.VariableIndex, InType, InNewValue);
	}

	const FAnimNextVariableReference Qualified = ResolveNameOnlyInputVariable(InVariable);
	if (!IsInputDomainVariable(Qualified))
	{
		return EPropertyBagResult::PropertyNotFound;
	}

	// Input storage is shared by the whole asset tree and hangs off the root, not this instance
	FAnimNextModuleInstance* RootInstance = OwningInstance != nullptr ? OwningInstance->GetRootInstance() : nullptr;
	if (RootInstance == nullptr)
	{
		return EPropertyBagResult::PropertyNotFound;
	}

	const TSharedPtr<FUAFInputVariableContext> InputContext = RootInstance->GetInputVariableContext();
	if (!InputContext.IsValid())
	{
		return EPropertyBagResult::PropertyNotFound;
	}

	return InputContext->DebugOverrideVariable(Qualified, InType, InNewValue);
}

void FUAFInstanceVariableData::DebugForEachVariable(TFunctionRef<void(const FAnimNextVariableReference&, const FAnimNextParamType&, EUAFVariableScope)> InFunction) const
{
	// Iterate Internal variables from the SaharedVariablesConteainers
	for (const TWeakPtr<FUAFInstanceVariableContainer>& SharedVariableSet : AllSharedVariableContainers)
	{
		const TSharedPtr<FUAFInstanceVariableContainer> PinnedVariableSet = SharedVariableSet.Pin();
		if (!PinnedVariableSet.IsValid())
		{
			continue;
		}

		const UObject* SourceObject = PinnedVariableSet->GetSourceObject();
		if (SourceObject == nullptr)
		{
			// Override-only containers have no declaring asset, so nothing can be named
			continue;
		}

		int32 VariableIndex = 0;
		PinnedVariableSet->ForEachVariable([&InFunction, &PinnedVariableSet, SourceObject](FName InName, const FAnimNextParamType& InType, int32)
		{
			const EUAFVariableScope Scope = UE::UAF::Private::GetContainerVariableScope(*PinnedVariableSet, InName);
			InFunction(FAnimNextVariableReference::FromName(InName, SourceObject), InType, Scope);
			return true;
		}, VariableIndex);
	}

	// Iterate Input variables from the InputVariablesContext
	FAnimNextModuleInstance* RootInstance = OwningInstance != nullptr ? OwningInstance->GetRootInstance() : nullptr;
	if (RootInstance == nullptr)
	{
		return;
	}

	if (const TSharedPtr<UE::UAF::FUAFInputVariableContext> InputContext = RootInstance->GetInputVariableContext())
	{
		InputContext->DebugForEachVariable([&InFunction](const FAnimNextVariableReference& InVariable, const FAnimNextParamType& InType)
		{
			InFunction(InVariable, InType, EUAFVariableScope::Input);
		});
	}
}
#endif // UAF_VARIABLE_OVERRIDES_ENABLED

bool FUAFInstanceVariableData::AccessVariablesStructInternal(const UScriptStruct* InStruct, TFunctionRef<void(FStructView)> InFunction) const
{
	const int32* FoundIndexPtr = AllSharedVariableContainersMap.Find(InStruct);
	if (FoundIndexPtr == nullptr)
	{
		return false;
	}

	TSharedPtr<FUAFInstanceVariableContainer> PinnedVariableSet = AllSharedVariableContainers[*FoundIndexPtr].Pin();
	check(PinnedVariableSet.IsValid());
	if (!PinnedVariableSet->VariablesContainer.IsType<FInstancedStruct>())
	{
		// Not an instanced struct (can be a set of overrides), so cant return a view
		return false;
	}

	InFunction(PinnedVariableSet->VariablesContainer.Get<FInstancedStruct>());
	return true;
}

void FUAFInstanceVariableData::ForEachVariablesStructInternal(TFunctionRef<void(FStructView)> InFunction) const
{
	for (const TWeakPtr<FUAFInstanceVariableContainer>& SharedVariableSet : AllSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> PinnedVariableSet = SharedVariableSet.Pin();
		check(PinnedVariableSet.IsValid());
		if (!PinnedVariableSet->VariablesContainer.IsType<FInstancedStruct>())
		{
			// Not an instanced struct (can be a set of overrides), so cant supply a view
			continue;
		}

		InFunction(PinnedVariableSet->VariablesContainer.Get<FInstancedStruct>());
	}
}

void FUAFInstanceVariableData::GetAllVariablesOfType(const FAnimNextParamType& InType, TArray<FAnimNextVariableReference>& OutVariables) const
{
	for (const TWeakPtr<FUAFInstanceVariableContainer>& SharedVariableSet : AllSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> PinnedVariableSet = SharedVariableSet.Pin();
		PinnedVariableSet->GetAllVariablesOfType(InType, OutVariables);
	}
}

void FUAFInstanceVariableData::ForEachVariable(TFunctionRef<bool(FName, const FAnimNextParamType&, int32)> InFunction) const
{
	int32 VariableIndex = 0;
	for (const TWeakPtr<FUAFInstanceVariableContainer>& SharedVariableSet : AllSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> PinnedVariableSet = SharedVariableSet.Pin();
		if (!PinnedVariableSet->ForEachVariable(InFunction, VariableIndex))
		{
			break;
		}
	}
}

void FUAFInstanceVariableData::AccessVariablePropertyByIndex(int32 InIndex, TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction)
{
	int32 VariableIndexOffset = 0;
	for (const TWeakPtr<FUAFInstanceVariableContainer>& SharedVariableSet : AllSharedVariableContainers)
	{
		TSharedPtr<FUAFInstanceVariableContainer> PinnedVariableSet = SharedVariableSet.Pin();
		const int32 BaseIndex = VariableIndexOffset;
		VariableIndexOffset += PinnedVariableSet->NumVariables;
		if (InIndex < VariableIndexOffset)
		{
			const FProperty* Property = nullptr;
			TArrayView<uint8> Data;
			PinnedVariableSet->AccessVariableUnchecked(InIndex - BaseIndex, Property, Data);
			InFunction(Property, Data);
			return;
		}
	}
}

void FUAFInstanceVariableData::AccessVariablePropertiesByIndex(TConstArrayView<int32> InIndices, TFunctionRef<void(int32, const FProperty*, TArrayView<uint8>)> InFunction)
{
	if (InIndices.IsEmpty())
	{
		return;
	}

	int32 MaxIndex = INDEX_NONE;
	for (const int32 Index : InIndices)
	{
		MaxIndex = FMath::Max(MaxIndex, Index);
	}

	// Callers often touch only the instance's own variables, which live in the first container, so pin no further than the highest index needs.
	TArray<TSharedPtr<FUAFInstanceVariableContainer>, TInlineAllocator<4>> PinnedContainers;
	int32 NumPinnedVariables = 0;
	for (const TWeakPtr<FUAFInstanceVariableContainer>& SharedVariableSet : AllSharedVariableContainers)
	{
		if (NumPinnedVariables > MaxIndex)
		{
			break;
		}

		TSharedPtr<FUAFInstanceVariableContainer> PinnedContainer = SharedVariableSet.Pin();
		NumPinnedVariables += PinnedContainer->NumVariables;
		PinnedContainers.Add(MoveTemp(PinnedContainer));
	}

	for (int32 Position = 0; Position < InIndices.Num(); ++Position)
	{
		int32 LocalIndex = InIndices[Position];
		if (LocalIndex < 0)
		{
			continue;
		}

		for (const TSharedPtr<FUAFInstanceVariableContainer>& Container : PinnedContainers)
		{
			if (LocalIndex < Container->NumVariables)
			{
				const FProperty* Property = nullptr;
				TArrayView<uint8> Data;
				Container->AccessVariableUnchecked(LocalIndex, Property, Data);
				InFunction(Position, Property, Data);
				break;
			}
			LocalIndex -= Container->NumVariables;
		}
	}
}

EPropertyBagResult FUAFInstanceVariableData::AccessVariableProperty(const FAnimNextVariableReference& InVariable,
	TFunctionRef<void(const FProperty*, TArrayView<uint8>)> InFunction)
{
	using namespace UE::UAF;

	FResolvedContainerSlot Slot;
	if (!ResolveContainerSlot(InVariable, Slot))
	{
		return AccessOutputVariableProperty(InVariable, InFunction);
	}

	const FProperty* Property = nullptr;
	TArrayView<uint8> Data;
	Slot.Container->AccessVariableUnchecked(Slot.VariableIndex, Property, Data);
	InFunction(Property, Data);
	return EPropertyBagResult::Success;
}

void FUAFInstanceVariableData::AddStructReferencedObjects(FReferenceCollector& Collector)
{
	for (const TSharedRef<FUAFInstanceVariableContainer>& SharedVariableSet : OwnedVariableContainers)
	{
		Collector.AddPropertyReferencesWithStructARO(FUAFInstanceVariableContainer::StaticStruct(), &SharedVariableSet.Get());
	}
}
