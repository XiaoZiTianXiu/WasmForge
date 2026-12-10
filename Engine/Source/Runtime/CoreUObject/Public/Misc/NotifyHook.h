// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	CoreMisc.h: General-purpose file utilities.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"

class FProperty;
struct FPropertyChangedEvent;

// Notification hook.
class FNotifyHook
{
public:
	virtual void NotifyPreChange( FProperty* PropertyAboutToChange ) {}
	virtual void NotifyPostChange( const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged ) {}
	COREUOBJECT_API virtual void NotifyPreChange( class FEditPropertyChain* PropertyAboutToChange );
	COREUOBJECT_API virtual void NotifyPostChange( const FPropertyChangedEvent& PropertyChangedEvent, class FEditPropertyChain* PropertyThatChanged );
};
