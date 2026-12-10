// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorDesc/ActorDescElementData.h"

#include "ActorDesc/ActorDescElementSelectionInterface.h"
#include "ActorDesc/ActorDescElementWorldInterface.h"
#include "ActorDesc/TedsActorDescUtils.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TypedElementSelectionColumns.h"
#include "Elements/Framework/TypedElementHandle.h"
#include "Elements/Framework/TypedElementList.h"
#include "Elements/Framework/TypedElementOwnerStore.h"
#include "Elements/Framework/TypedElementRegistry.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Elements/Interfaces/TypedElementSelectionInterface.h"
#include "Elements/Interfaces/TypedElementWorldInterface.h"
#include "WorldPartition/ActorDescContainerInstance.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"

namespace UE::Editor::DataStorage::UnloadedActor
{
	const FName NAME_ActorDesc("ActorDesc");

	UE_DEFINE_TYPED_ELEMENT_DATA_RTTI(FActorDescElementData);

	static TTypedElementOwnerStore<FActorDescElementData, const FWorldPartitionActorDescInstance*> GActorDescElementOwnerStore;

	void RegisterActorDescElementType()
	{
		UTypedElementRegistry* Registry = UTypedElementRegistry::GetInstance();
		if (!ensure(Registry))
		{
			return;
		}
		Registry->RegisterElementType<FActorDescElementData, true>(NAME_ActorDesc);
		Registry->RegisterElementInterface<ITypedElementSelectionInterface>(NAME_ActorDesc, NewObject<UActorDescElementSelectionInterface>());
		Registry->RegisterElementInterface<ITypedElementWorldInterface>(NAME_ActorDesc, NewObject<UActorDescElementWorldInterface>());
	}

	static TTypedElementOwner<FActorDescElementData> CreateActorDescElement(const FWorldPartitionActorDescInstance* Desc)
	{
		UTypedElementRegistry* Registry = UTypedElementRegistry::GetInstance();

		TTypedElementOwner<FActorDescElementData> Element;
		if (ensureMsgf(Registry, TEXT("ActorDesc typed element requested before the registry was available.")))
		{
			Element = Registry->CreateElement<FActorDescElementData>(NAME_ActorDesc);
		}

		if (Element)
		{
			Element.GetDataChecked().DescHandle = FWorldPartitionHandle(const_cast<FWorldPartitionActorDescInstance*>(Desc));
		}
		return Element;
	}

	FTypedElementHandle AcquireActorDescElementHandle(const FWorldPartitionActorDescInstance* Desc, const bool bAllowCreate)
	{
		if (!Desc)
		{
			return FTypedElementHandle();
		}

		TTypedElementOwnerScopedAccess<FActorDescElementData> Element = bAllowCreate
			? GActorDescElementOwnerStore.FindOrRegisterElementOwner(Desc, [Desc]() { return CreateActorDescElement(Desc); })
			: GActorDescElementOwnerStore.FindElementOwner(Desc);

		if (Element)
		{
			return Element->AcquireHandle();
		}
		return FTypedElementHandle();
	}

	void DestroyActorDescElement(const FWorldPartitionActorDescInstance* Desc)
	{
		TTypedElementOwner<FActorDescElementData> Element = GActorDescElementOwnerStore.UnregisterElementOwner(Desc);
		if (!Element)
		{
			return;
		}

		UTypedElementRegistry* Registry = UTypedElementRegistry::GetInstance();
		if (!Registry)
		{
			return;
		}

		// If anything still holds this handle (e.g. UTypedElementSelectionSet's ElementList), broadcast a replacement to a null handle
		// so listeners drop the reference. Mirrors EngineElementsLibrary's behavior for actor destruction routed through OnObjectsReplaced.
		if (Element.Private_GetInternalData()->GetRefCount() > 1)
		{
			TTuple<FTypedElementHandle, FTypedElementHandle> Redirect = MakeTuple(Element.AcquireHandle(), FTypedElementHandle());
			Registry->OnElementReplaced().Broadcast(MakeArrayView(&Redirect, 1));
		}

		Registry->DestroyElement(Element);
	}

	void CleanUpActorDescElementStore()
	{
		UTypedElementRegistry* Registry = UTypedElementRegistry::GetInstance();

		auto DestroyElement = [Registry](TTypedElementOwner<FActorDescElementData>&& Element)
		{
			if (Registry)
			{
				Registry->DestroyElement(Element);
			}
			else
			{
				Element.Private_DestroyNoRef();
			}
		};

		GActorDescElementOwnerStore.UnregisterElementOwners([](const TTypedElementOwner<FActorDescElementData>&)
		{
			return true;
		}, DestroyElement);
	}

	FWorldPartitionActorDescInstance* GetActorDescInstanceFromHandle(const FTypedElementHandle& InHandle, const bool bSilent)
	{
		const FActorDescElementData* Element = InHandle.GetData<FActorDescElementData>(bSilent);
		return Element ? *Element->DescHandle : nullptr;
	}
}

bool UActorDescElementSelectionInterface::SelectElement(const FTypedElementHandle& InElementHandle, const FTypedElementListPtr& InSelectionSet, const FTypedElementSelectionOptions& InSelectionOptions)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::UnloadedActor;

	const bool bChanged = ITypedElementSelectionInterface::SelectElement(InElementHandle, InSelectionSet, InSelectionOptions);
	if (bChanged)
	{
		if (const FWorldPartitionActorDescInstance* Desc = GetActorDescInstanceFromHandle(InElementHandle))
		{
			if (ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
			{
				const RowHandle Row = DataStorage->LookupMappedRow(GetActorDescMappingDomain(), GetActorDescMappingKey(Desc));
				if (DataStorage->IsRowAvailable(Row))
				{
					DataStorage->AddColumn(Row, FTypedElementSelectionColumn{ .SelectionSet = InSelectionOptions.GetNameForTEDSIntegration() });
				}
			}
		}
	}
	return bChanged;
}

bool UActorDescElementSelectionInterface::DeselectElement(const FTypedElementHandle& InElementHandle, const FTypedElementListPtr& InSelectionSet, const FTypedElementSelectionOptions& InSelectionOptions)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::UnloadedActor;

	const bool bChanged = ITypedElementSelectionInterface::DeselectElement(InElementHandle, InSelectionSet, InSelectionOptions);
	if (bChanged)
	{
		if (const FWorldPartitionActorDescInstance* Desc = GetActorDescInstanceFromHandle(InElementHandle))
		{
			if (ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
			{
				const RowHandle Row = DataStorage->LookupMappedRow(GetActorDescMappingDomain(), GetActorDescMappingKey(Desc));
				if (DataStorage->IsRowAvailable(Row))
				{
					DataStorage->RemoveColumn(Row, FTypedElementSelectionColumn::StaticStruct());
				}
			}
		}
	}
	return bChanged;
}

bool UActorDescElementWorldInterface::GetBounds(const FTypedElementHandle& InElementHandle, FBoxSphereBounds& OutBounds)
{
	using namespace UE::Editor::DataStorage::UnloadedActor;

	if (const FWorldPartitionActorDescInstance* Desc = GetActorDescInstanceFromHandle(InElementHandle))
	{
		const FBox EditorBounds = Desc->GetEditorBounds();
		if (EditorBounds.IsValid)
		{
			OutBounds = FBoxSphereBounds(EditorBounds);
			return true;
		}
	}
	return false;
}
