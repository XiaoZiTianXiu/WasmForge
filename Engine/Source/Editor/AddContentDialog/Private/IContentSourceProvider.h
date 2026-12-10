// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IContentSource.h"

/** Defines methods for an object which provides IContentSource objects for use with the SAddContentDialog. */
class IContentSourceProvider
{
public:
	DECLARE_DELEGATE(FOnContentSourcesChanged);

public:
	/** Gets the available content sources. */
	virtual const TArray<TSharedRef<IContentSource>>& GetContentSources() const = 0;

	/** Sets the delegate which will be executed when the avaialble content sources change */
	virtual void SetContentSourcesChanged(FOnContentSourcesChanged OnContentSourcesChangedIn) = 0;

	virtual ~IContentSourceProvider() = default;
};
