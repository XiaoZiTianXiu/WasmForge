// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Model/Item/IItemSourceModel.h"
#include "Replication/Editor/Model/ObjectSource/IObjectSourceModel.h"

namespace UE::ConcertClientSharedSlate
{
	/** Gets all the actors in the current GWorld */
	class CONCERTCLIENTSHAREDSLATE_API FWorldActorSource : public ConcertSharedSlate::IObjectSourceModel
	{
	public:

		//~ Begin IObjectSourceModel Interface
		virtual ConcertSharedSlate::FSourceDisplayInfo GetDisplayInfo() const override;
		UE_DEPRECATED_OVERRIDE(5.5, "No longer in use")
		virtual uint32 GetNumSelectableItems() const override;
		virtual void EnumerateSelectableItems(TFunctionRef<EBreakBehavior(const ConcertSharedSlate::FSelectableObjectInfo& SelectableOption)> Delegate) const override;
		//~ End IObjectSourceModel Interface
	};
}


