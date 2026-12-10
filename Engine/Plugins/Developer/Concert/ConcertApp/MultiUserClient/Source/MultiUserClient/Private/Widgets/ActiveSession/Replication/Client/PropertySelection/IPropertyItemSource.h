// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Model/Item/IItemSourceModel.h"
#include "Replication/Data/ConcertPropertySelection.h"
#include "Replication/Editor/View/IPropertyAssignmentView.h"

#include "Containers/Array.h"

namespace UE::MultiUserClient::Replication
{
	struct FUserSelectableProperty
	{
		/** The objects for which this property is selected */
		ConcertSharedSlate::FObjectGroup ObjectGroup;
		/** The property shown to the user as option. */
		FConcertPropertyChain RootProperty;
		/** The properties that become (un)selected when the user (un)selects RootProperty. Contains RootProperty. */
		TArray<FConcertPropertyChain> PropertiesToAdd;

		FUserSelectableProperty(ConcertSharedSlate::FObjectGroup ObjectGroup, FConcertPropertyChain Property, TArray<FConcertPropertyChain> PropertiesToAdd)
			: ObjectGroup(MoveTemp(ObjectGroup))
			, RootProperty(MoveTemp(Property))
			, PropertiesToAdd(MoveTemp(PropertiesToAdd))
		{}
	};
	
	using IPropertyItemSource = ConcertSharedSlate::IItemSourceModel<FUserSelectableProperty>;
}

