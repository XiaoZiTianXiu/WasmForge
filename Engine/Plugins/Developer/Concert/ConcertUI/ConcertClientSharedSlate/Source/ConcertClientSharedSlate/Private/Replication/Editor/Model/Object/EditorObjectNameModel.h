// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Replication/ObjectNameUtils.h"
#include "Replication/Editor/Model/Object/IObjectNameModel.h"

namespace UE::ConcertClientSharedSlate
{
	/** Name model that uses editor data for determining display names: actors use their labels, components ask USubobjectDataSubsystem.  */
	class FEditorObjectNameModel : public ConcertSharedSlate::IObjectNameModel
	{
	public:
		
		//~ Begin IObjectNameModel Interface
		virtual FText GetObjectDisplayName(const TSoftObjectPtr<>& ObjectPath) const override { return ConcertClientSharedSlate::GetObjectDisplayName(ObjectPath); }
		//~ End IObjectNameModel Interface
	};
}

