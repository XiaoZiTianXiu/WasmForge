// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

class UClass;
struct FConcertPropertyChain;

namespace UE::ConcertReplicationScriptingEditor
{
	DECLARE_DELEGATE(FOnPressed);
	
	DECLARE_DELEGATE_OneParam(FOnClassChanged, const UClass* Class);
	DECLARE_DELEGATE_TwoParams(FOnSelectedPropertiesChanged, const FConcertPropertyChain& Property, bool bIsSelected);
}