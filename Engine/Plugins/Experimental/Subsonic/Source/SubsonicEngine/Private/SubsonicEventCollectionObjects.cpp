// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicEventCollectionObjects.h"

#include "AudioDevice.h"
#include "Engine/World.h"
#include "SubsonicCoreLog.h"
#include "SubsonicExecutor.h"
#include "SubsonicHandles.h"
#include "SubsonicParameterStore.h"


namespace UE::Subsonic
{
	const Core::FSubsonicEventCollectionDefinition& USubsonicEventCollection::GetDefinition() const
	{
		return CollectionDefinition;
	}

#if WITH_EDITOR
	FName USubsonicEventCollection::GetDefinitionPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(USubsonicEventCollection, CollectionDefinition);
	}
#endif // WITH_EDITOR

	Core::FCollectionHandle USubsonicEventCollection::GetHandle() const
	{
#if WITH_EDITORONLY_DATA
		FName CollectionName;
		if (const UPackage* CollectionPackage = GetPackage())
		{
			const FTopLevelAssetPath AssetPath(CollectionPackage);
			CollectionName = AssetPath.GetPackageName();
		}
#endif // WITH_EDITORONLY_DATA

		return Core::FCollectionHandle
		{
#if WITH_EDITORONLY_DATA
			.CollectionName = CollectionName,
#endif // WITH_EDITORONLY_DATA
			.CollectionId = CollectionDefinition.GetCollectionId(),
		};
	}

#if WITH_EDITOR
	Core::FSubsonicEventCollectionDefinition& USubsonicEventCollection::GetMutableDefinition()
	{
		return CollectionDefinition;
	}

	void USubsonicEventCollection::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
	{
		Super::PostEditChangeChainProperty(PropertyChangedEvent);

#if WITH_EDITORONLY_DATA
		// The FInstancedPropertyBag UPROPERTY inside FSubsonicParameterStore is the
		// schema/value boundary: a chain ending at this node indicates a structural
		// edit (parameter add / remove / rename / type change); a chain extending
		// past it indicates a value-only edit on a bag entry. Bindings can only be
		// invalidated by structural edits, so only those should run the prompt.
		const FName BagPropName = FSubsonicParameterStore::GetParametersPropertyName();
		const FName BindingsPropName = Core::FSubsonicEventActionBase::GetBindingsParameterName();

		bool bIsParameterChange = false;
		bool bIsStructuralChange = false;

		for (auto* Node = PropertyChangedEvent.PropertyChain.GetHead(); Node; Node = Node->GetNextNode())
		{
			const FName PropName = Node->GetValue()->GetFName();

			if (PropName == BindingsPropName)
			{
				bIsParameterChange = true;
				bIsStructuralChange = true;
				break;
			}

			if (PropName == BagPropName)
			{
				bIsParameterChange = true;
				bIsStructuralChange = (Node->GetNextNode() == nullptr);
				break;
			}
		}

		if (bIsStructuralChange)
		{
			CollectionDefinition.RemoveStaleBindings(GetHandle(), true /* bPromptRemoval */);
		}
		if (bIsParameterChange)
		{
			CollectionDefinition.BindAllParameters();
		}
#endif // WITH_EDITORONLY_DATA
	}

	void USubsonicEventCollection::PostEditUndo()
	{
		Super::PostEditUndo();

		CollectionDefinition.RemoveStaleBindings(GetHandle());
		CollectionDefinition.BindAllParameters();
	}
#endif // WITH_EDITOR


	void USubsonicEventCollection::SetDefinition(Core::FSubsonicEventCollectionDefinition&& Definition)
	{
		CollectionDefinition = MoveTemp(Definition);
	}

	void USubsonicEventCollection::PostInitProperties()
	{
		Super::PostInitProperties();
		CollectionDefinition.AssignId();
	}

	void USubsonicEventCollection::PostLoad()
	{
		checkf(CollectionDefinition.IsValid(), TEXT("Definition should have an assigned Id by this point (via PostInitProperties)"));

		Super::PostLoad();

		Audio::FDeviceId DeviceId = INDEX_NONE;
		if (const UWorld* World = GetWorld())
		{
			if (const FAudioDevice* AudioDevice = World->GetAudioDeviceRaw())
			{
				DeviceId = AudioDevice->DeviceID;
			}
		}

		CollectionDefinition.Register(GetHandle(), DeviceId);

#if WITH_EDITOR
		// Fan out PostLoad to every action so subclasses can perform per-action load-time fixup
		// (e.g. rebuild transient parameter metadata derived from referenced sound assets).
		for (TPair<FGameplayTag, Core::FSubsonicEvent>& EventPair : CollectionDefinition.GetMutableEvents())
		{
			for (Core::FSubsonicEventActionDefinition& ActionDef : EventPair.Value.GetMutableActionCollection())
			{
				if (Core::FSubsonicEventActionBase* ActionBase = ActionDef.GetMutableActionBase())
				{
					ActionBase->OnPostLoad();
				}
			}
		}
#endif // WITH_EDITOR
	}

	void USubsonicEventCollection::BeginDestroy()
	{
		CollectionDefinition.Unregister();
		Super::BeginDestroy();
	}

	void USubsonicEventCollectionExecutor::BeginDestroy()
	{
		Executor.Reset();
		Super::BeginDestroy();
	}

	USubsonicEventCollectionExecutor* USubsonicEventCollectionExecutor::Create(UObject& Parent, FName Name, const USubsonicEventCollection& InCollection, Audio::FDeviceId DeviceId)
	{
		if (USubsonicEventCollectionExecutor* NewExecutor = NewObject<USubsonicEventCollectionExecutor>(&Parent, Name, RF_Transient))
		{
			class FEventCollectionAccessor : public Core::FSubsonicExecutor::ICollectionAccessor
			{
				// Parent USubsonicEventExecutor contains strong ptr, so no need
				// to induce GC overhead by making this a strong pointer.
				TWeakObjectPtr<const USubsonicEventCollection> Collection;

			public:
				FEventCollectionAccessor(const USubsonicEventCollection& InCol)
					: Collection(TWeakObjectPtr<const USubsonicEventCollection>(&InCol))
				{
				}

				virtual ~FEventCollectionAccessor() = default;

				const Core::FSubsonicEventCollectionDefinition* GetDefinition() const override final
				{
					if (Collection.IsValid())
					{
						return &Collection->GetDefinition();
					}

					return nullptr;
				}

				Core::FCollectionHandle GetHandle() const override final
				{
					if (Collection.IsValid())
					{
						return Collection->GetHandle();
					}

					return Core::FCollectionHandle();
				}
			};

			NewExecutor->Collection = &InCollection;
			NewExecutor->Executor = Core::FSubsonicExecutor::Create(DeviceId, MakeUnique<FEventCollectionAccessor>(InCollection));
			return NewExecutor;
		}

		return nullptr;
	}

	bool USubsonicEventCollectionExecutor::ExecuteEvent(FGameplayTag EventTag, const FSubsonicParameterStore& Parameters)
	{
		return Executor.IsValid() && Executor->IsValid() && Executor->ExecuteEvent(EventTag.GetTagName(), Parameters);
	}

	void USubsonicEventCollectionExecutor::InflateStoreFromPinValues(FSubsonicParameterStore& OutStore, TConstArrayView<FPinValueRef> PinValues)
	{
		for (const FPinValueRef& Pin : PinValues)
		{
			if (!Pin.Name.IsNone() && Pin.Property && Pin.Address)
			{
				OutStore.SetValue(Pin.Name, Pin.Property, Pin.Address);
			}
		}
	}

	bool USubsonicEventCollectionExecutor::ExecuteWithPinValues(FGameplayTag EventTag, TConstArrayView<FPinValueRef> PinValues, const FSubsonicParameterStore& Override)
	{
		if (Executor.IsValid() && Executor->IsValid())
		{
			// Layer the per-pin values first, then overlay Override on top so advanced override-pin values win on conflicting keys.
			FSubsonicParameterStore Store;
			InflateStoreFromPinValues(Store, PinValues);
			Store.MergeFrom(Override);

			return Executor->ExecuteEvent(EventTag.GetTagName(), Store);
		}

		return false;
	}

	DEFINE_FUNCTION(USubsonicEventCollectionExecutor::execExecuteEventBP)
	{
		// Declared parameters first, in declaration order: EventTag (FGameplayTag, by value)
		// then Override (FSubsonicParameterStore, by ref due to UPARAM(Ref)).
		P_GET_STRUCT(FGameplayTag, EventTag);
		P_GET_STRUCT_REF(FSubsonicParameterStore, Override);

		// Variadic tail: (FName, wildcard) pairs until the BP VM emits
		// EX_EndFunctionParms. The pin layout is enforced by the K2Node's
		// ExpandNode, which always emits paired Name/Value pins so the
		// loop steps two args per iteration. TInlineAllocator avoids the
		// heap for typical event payload sizes.
		TArray<FPinValueRef, TInlineAllocator<8>> PinValues;
		while (*Stack.Code != EX_EndFunctionParms)
		{
			FPinValueRef Pin;
			Stack.StepCompiledIn<FNameProperty>(&Pin.Name);

			Stack.MostRecentProperty = nullptr;
			Stack.MostRecentPropertyAddress = nullptr;
			Stack.StepCompiledIn<FProperty>(nullptr);
			Pin.Property = Stack.MostRecentProperty;
			Pin.Address = Stack.MostRecentPropertyAddress;

			PinValues.Add(Pin);
		}

		P_FINISH;

		P_NATIVE_BEGIN;
		bool bResult = false;
		if (USubsonicEventCollectionExecutor* Self = P_THIS)
		{
			bResult = Self->ExecuteWithPinValues(EventTag, PinValues, Override);
		}
		*static_cast<bool*>(RESULT_PARAM) = bResult;
		P_NATIVE_END;
	}

	bool USubsonicEventCollectionExecutor::ExecuteEventBP(FGameplayTag /*EventTag*/, const FSubsonicParameterStore& /*Override*/)
	{
		// CustomThunk placeholder: real dispatch runs in execExecuteEventBP.
		// UHT requires a definition for CustomThunk UFUNCTIONs even though the
		// generated bytecode path never invokes this body.
		checkNoEntry();
		return false;
	}

	const USubsonicEventCollection& USubsonicEventCollectionExecutor::GetCollectionChecked() const
	{
		check(Collection.Get());
		return *Collection.Get();
	}

	const USubsonicEventCollection* USubsonicEventCollectionExecutor::GetCollection() const
	{
		return Collection.Get();
	}

	const Core::FSubsonicExecutor& USubsonicEventCollectionExecutor::GetExecutor() const
	{
		check(IsValid());
		return *Executor.Get();
	}

	bool USubsonicEventCollectionExecutor::IsValid() const
	{
		return Executor.IsValid() && Executor->IsValid() && GetCollection() != nullptr;
	}

	void USubsonicEventCollectionExecutor::Unregister()
	{
		if (Executor.IsValid())
		{
			Executor->Unregister();
			Executor.Reset();
		}

		Collection = nullptr;
	}
} // namespace UE::Subsonic
