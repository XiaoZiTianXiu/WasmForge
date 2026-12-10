// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UnrealEdMisc.h"

class FSceneOutlinerDelegates
{
public:
	/** Return a single FSceneOutlinerDelegates object */
	static FSceneOutlinerDelegates& Get()
	{
		// return the singleton object
		static FSceneOutlinerDelegates Singleton;
		return Singleton;
	}

	/**	Broadcasts whenever the current selection changes */
	FSimpleMulticastDelegate SelectionChanged;

	/** Broadcasts whenever a Component Selection Changes */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnComponentSelectionChanged, class UActorComponent*);
	FOnComponentSelectionChanged OnComponentSelectionChanged;

	/** Broadcasts whenever a Component has been modified */
	FSimpleMulticastDelegate OnComponentsUpdated;

};
