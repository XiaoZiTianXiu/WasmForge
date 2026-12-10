// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolResourceProvider.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "HAL/CriticalSection.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UObject;
class USelection;
class UTypedElementSelectionSet;

class FModelContextProtocolSelectionResourceProvider final : public IModelContextProtocolResourceProvider
{
public:
	MODELCONTEXTPROTOCOLEDITOR_API FModelContextProtocolSelectionResourceProvider();
	virtual MODELCONTEXTPROTOCOLEDITOR_API ~FModelContextProtocolSelectionResourceProvider() override;
	virtual MODELCONTEXTPROTOCOLEDITOR_API void ListResources(FModelContextProtocolResourceDescriptorList& OutResourceDescriptors) const override;
	virtual MODELCONTEXTPROTOCOLEDITOR_API bool CanReadResource(const FString& Uri) const override;
	virtual MODELCONTEXTPROTOCOLEDITOR_API TValueOrError<FModelContextProtocolResource, FString> ReadResource(const FString& Uri) const override;

private:
#if WITH_TESTS
	friend class FSelectionResourceProviderTestAccessor;
#endif

	void OnSelectionChanged(UObject* Selection);
	void OnObjectSelected(UObject* Object);
	void BindTypedSelectionSet(UTypedElementSelectionSet* SelectionSet);
	void OnActorSelectionSetChanged(USelection* Selection, UTypedElementSelectionSet* OldSelectionSet, UTypedElementSelectionSet* NewSelectionSet);
	void OnActorSelectionChanged(const UTypedElementSelectionSet* SelectionSet);
	void OnObjectRenamed(UObject* Object, UObject* OldOuter, FName OldName);
	void FlushPendingRename();
	bool IsInSelectedActorPath(const UObject* Object) const;
	void UpdateSelectedActorPathObjects();
	void Invalidate();

	FDelegateHandle SelectionChangedHandle;
	FDelegateHandle ObjectSelectedHandle;
	FDelegateHandle SelectionSetChangedHandle;
	FDelegateHandle TypedSelectionChangedHandle;
	FDelegateHandle ObjectRenamedHandle;
	FDelegateHandle EndFrameHandle;
	TWeakObjectPtr<UTypedElementSelectionSet> TypedSelectionSet;
	TArray<FObjectKey> LastActorSelection;
	FCriticalSection SelectedActorPathObjectsMutex;
	TSet<FObjectKey> SelectedActorPathObjects;
	bool bPendingRename = false;
	uint64 Revision = 0;
};

#if WITH_TESTS
class FSelectionResourceProviderTestAccessor
{
public:
	static MODELCONTEXTPROTOCOLEDITOR_API void NotifyObjectRenamed(FModelContextProtocolSelectionResourceProvider& Provider, UObject* Object);
};
#endif
