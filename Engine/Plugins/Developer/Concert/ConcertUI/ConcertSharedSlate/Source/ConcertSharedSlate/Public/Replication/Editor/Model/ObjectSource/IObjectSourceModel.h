// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Model/Item/IItemSourceModel.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UObject;

namespace UE::ConcertSharedSlate
{
	/** Info about a selectable object */
	struct FSelectableObjectInfo
	{
		FSelectableObjectInfo(UObject& Object) : Object(&Object) {}
		
		TWeakObjectPtr<UObject> Object;
	};
	
	/**
	 * A specific object source, e.g. like actors, components from an actor (right-click), etc.
	 * @see IObjectSelectionSourceModel.
	 */
	using IObjectSourceModel = ConcertSharedSlate::IItemSourceModel<FSelectableObjectInfo>;
}
