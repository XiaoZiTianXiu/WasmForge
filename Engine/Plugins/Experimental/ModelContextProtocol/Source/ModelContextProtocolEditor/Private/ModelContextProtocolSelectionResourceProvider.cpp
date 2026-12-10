// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSelectionResourceProvider.h"

#include "ModelContextProtocolResources.h"
#include "Editor.h"
#include "Elements/Framework/TypedElementSelectionSet.h"
#include "Elements/Interfaces/TypedElementObjectInterface.h"
#include "GameFramework/Actor.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeLock.h"
#include "Selection.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UObjectGlobals.h"

namespace UE::ModelContextProtocol::Private
{
	static constexpr const TCHAR* ActorSelectionUri = TEXT("unreal://editor/selection/actors");

	static TArray<FObjectKey> GetActorSelectionKeys(USelection* Selection)
	{
		TArray<FObjectKey> ActorKeys;
		if (Selection)
		{
			for (FSelectionIterator Iterator(*Selection); Iterator; ++Iterator)
			{
				if (const AActor* Actor = Cast<AActor>(*Iterator); IsValid(Actor))
				{
					ActorKeys.Emplace(Actor);
				}
			}
		}
		return ActorKeys;
	}
}

FModelContextProtocolSelectionResourceProvider::FModelContextProtocolSelectionResourceProvider()
{
	check(IsInGameThread());
	SelectionChangedHandle = USelection::SelectionChangedEvent.AddRaw(this, &FModelContextProtocolSelectionResourceProvider::OnSelectionChanged);
	SelectionSetChangedHandle = USelection::SelectionElementSelectionPtrChanged.AddRaw(this, &FModelContextProtocolSelectionResourceProvider::OnActorSelectionSetChanged);
	if (USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr)
	{
		BindTypedSelectionSet(Selection->GetElementSelectionSet());
		LastActorSelection = UE::ModelContextProtocol::Private::GetActorSelectionKeys(Selection);
	}
	UpdateSelectedActorPathObjects();
	EndFrameHandle = FCoreDelegates::OnEndFrame.AddRaw(this, &FModelContextProtocolSelectionResourceProvider::FlushPendingRename);
	ObjectRenamedHandle = FCoreUObjectDelegates::OnObjectRenamed.AddRaw(this, &FModelContextProtocolSelectionResourceProvider::OnObjectRenamed);
}

FModelContextProtocolSelectionResourceProvider::~FModelContextProtocolSelectionResourceProvider()
{
	check(IsInGameThread());
	FCoreUObjectDelegates::OnObjectRenamed.Remove(ObjectRenamedHandle);
	FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);
	USelection::SelectionElementSelectionPtrChanged.Remove(SelectionSetChangedHandle);
	BindTypedSelectionSet(nullptr);
	USelection::SelectionChangedEvent.Remove(SelectionChangedHandle);
}

void FModelContextProtocolSelectionResourceProvider::ListResources(FModelContextProtocolResourceDescriptorList& OutResourceDescriptors) const
{
	OutResourceDescriptors.Add(FModelContextProtocolResourceDescriptor(UE::ModelContextProtocol::Private::ActorSelectionUri, FString(TEXT("Actor selection")), {}, FString(TEXT("Current selected actor paths and selection revision")), FString(TEXT("application/json"))), AsShared());
}

bool FModelContextProtocolSelectionResourceProvider::CanReadResource(const FString& Uri) const
{
	return Uri.Equals(UE::ModelContextProtocol::Private::ActorSelectionUri, ESearchCase::CaseSensitive);
}

TValueOrError<FModelContextProtocolResource, FString> FModelContextProtocolSelectionResourceProvider::ReadResource(const FString& Uri) const
{
	check(IsInGameThread());
	if (!CanReadResource(Uri))
	{
		return MakeError(FString::Printf(TEXT("Resource not found: %s"), *Uri));
	}
	TArray<TSharedPtr<FJsonValue>> ActorPaths;
	if (GEditor && GEditor->GetSelectedActors())
	{
		for (FSelectionIterator Iterator(*GEditor->GetSelectedActors()); Iterator; ++Iterator)
		{
			if (const AActor* Actor = Cast<AActor>(*Iterator); IsValid(Actor))
			{
				ActorPaths.Add(MakeShared<FJsonValueString>(Actor->GetPathName()));
			}
		}
	}
	auto Snapshot = MakeShared<FJsonObject>();
	Snapshot->SetNumberField(TEXT("revision"), static_cast<double>(Revision));
	Snapshot->SetArrayField(TEXT("actors"), MoveTemp(ActorPaths));
	FString Text;
	FJsonSerializer::Serialize(Snapshot, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text));
	return MakeValue(FModelContextProtocolResource(Uri, MoveTemp(Text), FString(TEXT("Actor selection")), {}, FString(TEXT("application/json"))));
}

void FModelContextProtocolSelectionResourceProvider::OnSelectionChanged(UObject* Selection)
{
	if (!Selection || (GEditor && Selection == GEditor->GetSelectedActors()))
	{
		OnActorSelectionChanged(TypedSelectionSet.Get());
	}
}

void FModelContextProtocolSelectionResourceProvider::OnObjectSelected(UObject* Object)
{
	if (IsValid(Object) && Object->IsA<AActor>())
	{
		OnActorSelectionChanged(TypedSelectionSet.Get());
	}
}

void FModelContextProtocolSelectionResourceProvider::BindTypedSelectionSet(UTypedElementSelectionSet* SelectionSet)
{
	if (UTypedElementSelectionSet* PreviousSelectionSet = TypedSelectionSet.Get())
	{
		PreviousSelectionSet->OnChanged().Remove(TypedSelectionChangedHandle);
		PreviousSelectionSet->Legacy_GetElementListSync().OnSyncEvent().Remove(ObjectSelectedHandle);
	}
	TypedSelectionSet = SelectionSet;
	TypedSelectionChangedHandle.Reset();
	ObjectSelectedHandle.Reset();
	if (SelectionSet)
	{
		TypedSelectionChangedHandle = SelectionSet->OnChanged().AddRaw(this, &FModelContextProtocolSelectionResourceProvider::OnActorSelectionChanged);
		ObjectSelectedHandle = SelectionSet->Legacy_GetElementListSync().OnSyncEvent().AddLambda([this](const FTypedElementList& Elements, FTypedElementList::FLegacySync::ESyncType Type, const FTypedElementHandle& Handle, bool bWithinBatch)
		{
			using ESyncType = FTypedElementList::FLegacySync::ESyncType;
			if (!bWithinBatch && (Type == ESyncType::Added || Type == ESyncType::Removed) && Handle && Handle.GetId().GetTypeId() != 0)
			{
				if (const auto Element = Elements.GetElement<ITypedElementObjectInterface>(Handle))
				{
					OnObjectSelected(Element.GetObject());
				}
			}
		});
	}
}

void FModelContextProtocolSelectionResourceProvider::OnActorSelectionSetChanged(USelection* Selection, UTypedElementSelectionSet* OldSelectionSet, UTypedElementSelectionSet* NewSelectionSet)
{
	if (OldSelectionSet != NewSelectionSet && GEditor && Selection == GEditor->GetSelectedActors())
	{
		BindTypedSelectionSet(NewSelectionSet);
		OnActorSelectionChanged(NewSelectionSet);
	}
}

void FModelContextProtocolSelectionResourceProvider::OnActorSelectionChanged(const UTypedElementSelectionSet* SelectionSet)
{
	if (SelectionSet != TypedSelectionSet.Get())
	{
		return;
	}
	TArray<FObjectKey> ActorSelection = UE::ModelContextProtocol::Private::GetActorSelectionKeys(GEditor ? GEditor->GetSelectedActors() : nullptr);
	if (LastActorSelection != ActorSelection)
	{
		LastActorSelection = MoveTemp(ActorSelection);
		Invalidate();
	}
}

void FModelContextProtocolSelectionResourceProvider::OnObjectRenamed(UObject* Object, UObject*, FName)
{
	if (IsInGameThread())
	{
		if (IsInSelectedActorPath(Object)) { Invalidate(); }
		return;
	}
	FScopeLock Lock(&SelectedActorPathObjectsMutex);
	bPendingRename = bPendingRename || SelectedActorPathObjects.Contains(FObjectKey(Object));
}

void FModelContextProtocolSelectionResourceProvider::FlushPendingRename()
{
	check(IsInGameThread());
	{
		FScopeLock Lock(&SelectedActorPathObjectsMutex);
		if (!bPendingRename)
		{
			return;
		}
		bPendingRename = false;
	}
	Invalidate();
}

bool FModelContextProtocolSelectionResourceProvider::IsInSelectedActorPath(const UObject* Object) const
{
	USelection* Selection = Object && GEditor ? GEditor->GetSelectedActors() : nullptr;
	if (!Selection)
	{
		return false;
	}
	for (FSelectionIterator Iterator(*Selection); Iterator; ++Iterator)
	{
		if (const AActor* Actor = Cast<AActor>(*Iterator); IsValid(Actor) && (Actor == Object || Actor->IsInOuter(Object)))
		{
			return true;
		}
	}
	return false;
}

void FModelContextProtocolSelectionResourceProvider::UpdateSelectedActorPathObjects()
{
	TSet<FObjectKey> PathObjects;
	if (USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr)
	{
		for (FSelectionIterator Iterator(*Selection); Iterator; ++Iterator)
		{
			if (const AActor* Actor = Cast<AActor>(*Iterator); IsValid(Actor))
			{
				for (const UObject* Object = Actor; Object; Object = Object->GetOuter())
				{
					PathObjects.Emplace(Object);
				}
			}
		}
	}
	FScopeLock Lock(&SelectedActorPathObjectsMutex);
	SelectedActorPathObjects = MoveTemp(PathObjects);
}

void FModelContextProtocolSelectionResourceProvider::Invalidate()
{
	check(IsInGameThread());
	UpdateSelectedActorPathObjects();
	++Revision;
	OnResourceChanged().Broadcast(UE::ModelContextProtocol::Private::ActorSelectionUri);
}

#if WITH_TESTS
void FSelectionResourceProviderTestAccessor::NotifyObjectRenamed(FModelContextProtocolSelectionResourceProvider& Provider, UObject* Object)
{
	Provider.OnObjectRenamed(Object, nullptr, NAME_None);
}
#endif
