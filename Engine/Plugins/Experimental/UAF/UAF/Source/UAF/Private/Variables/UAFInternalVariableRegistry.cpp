// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFInternalVariableRegistry.h"

#include "Variables/UAFInstanceVariableContainer.h"

namespace UE::UAF
{

TSharedRef<FUAFInstanceVariableContainer> FUAFInternalVariableRegistry::GetOrCreateContainer(const UObject* InSource, const FUAFAssetInstance& InFirstReferencingInstance)
{
	check(InSource != nullptr);

	// No lock: the owning FAnimNextModuleInstance's work never runs concurrently with itself.
	const TObjectKey<const UObject> Key(InSource);
	if (const TWeakPtr<FUAFInstanceVariableContainer>* FoundContainer = Containers.Find(Key))
	{
		if (TSharedPtr<FUAFInstanceVariableContainer> PinnedContainer = FoundContainer->Pin())
		{
			return PinnedContainer.ToSharedRef();
		}
		// Stale entry: the last referencing instance died
	}

	TSharedRef<FUAFInstanceVariableContainer> NewContainer = MakeShared<FUAFInstanceVariableContainer>(InFirstReferencingInstance, InSource);
	Containers.Add(Key, NewContainer.ToWeakPtr());
	return NewContainer;
}

TSharedPtr<FUAFInstanceVariableContainer> FUAFInternalVariableRegistry::FindContainer(const UObject* InSource)
{
	if (InSource == nullptr)
	{
		return nullptr;
	}

	if (const TWeakPtr<FUAFInstanceVariableContainer>* FoundContainer = Containers.Find(TObjectKey<const UObject>(InSource)))
	{
		return FoundContainer->Pin();
	}
	return nullptr;
}

} // namespace UE::UAF
