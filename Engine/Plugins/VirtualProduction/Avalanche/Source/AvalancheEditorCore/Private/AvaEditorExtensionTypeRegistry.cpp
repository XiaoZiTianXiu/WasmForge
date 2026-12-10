// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaEditorExtensionTypeRegistry.h"

FAvaEditorExtensionTypeRegistry::~FAvaEditorExtensionTypeRegistry()
{
	Shutdown();
}

FAvaEditorExtensionTypeRegistry& FAvaEditorExtensionTypeRegistry::Get()
{
	static FAvaEditorExtensionTypeRegistry Registry;
	return Registry;
}

void FAvaEditorExtensionTypeRegistry::RegisterExtensionType(const TSharedRef<IAvaEditorExtension>& InExtension, FAvaEditorExtensionType&& InType)
{
	bool bIsAlreadyInSet;
	FSetElementId ElementId = ExtensionTypes.Emplace(MoveTemp(InType), &bIsAlreadyInSet);

	FAvaEditorExtensionType& ExtensionType = ExtensionTypes[ElementId];
	ExtensionType.Extensions.Add(InExtension);

	// If first time initializing call StaticStartup()
	if (!bIsAlreadyInSet && ExtensionType.Startup)
	{
		(*ExtensionType.Startup)();
	}
}

void FAvaEditorExtensionTypeRegistry::Shutdown()
{
	for (FAvaEditorExtensionType& ExtensionType : ExtensionTypes)
	{
		if (ExtensionType.Shutdown)
		{
			(*ExtensionType.Shutdown)();
		}
	}
	ExtensionTypes.Empty();
}

void FAvaEditorExtensionTypeRegistry::RemoveStaleEntries()
{
	for (TSet<FAvaEditorExtensionType>::TIterator Iter(ExtensionTypes); Iter; ++Iter)
	{
		FAvaEditorExtensionType& ExtensionType = *Iter;
		ExtensionType.Extensions.RemoveAll([](const TWeakPtr<IAvaEditorExtension>& InExtension)
		{
			return !InExtension.IsValid();
		});

		// If no live extensions remaining, call StaticShutdown()
		if (ExtensionType.Extensions.IsEmpty())
		{
			if (ExtensionType.Shutdown)
			{
				(*ExtensionType.Shutdown)();	
			}
			Iter.RemoveCurrent();
		}
	}
}
