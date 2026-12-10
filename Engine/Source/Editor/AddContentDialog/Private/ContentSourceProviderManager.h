// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/SharedPointer.h"

class IContentSourceProvider;

/** Provides methods for registering and getting registered content source providers. */
class FContentSourceProviderManager
{
public:
	/** Registers a content source provider. */
	void RegisterContentSourceProvider(TSharedRef<IContentSourceProvider> ContentSourceProvider);

	/** Gets and array of the currently registered content source providers. */
	const TArray<TSharedRef<IContentSourceProvider>>* GetContentSourceProviders();

private:
	/** The registered content source providers. */
	TArray<TSharedRef<IContentSourceProvider>> ContentSourceProviders;
};
