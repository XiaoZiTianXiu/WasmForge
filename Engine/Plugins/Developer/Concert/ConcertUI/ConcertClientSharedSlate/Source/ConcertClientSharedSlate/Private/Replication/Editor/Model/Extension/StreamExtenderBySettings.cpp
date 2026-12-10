// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Editor/Model/Extension/StreamExtenderBySettings.h"

#include "Replication/Data/ConcertPropertySelection.h"
#include "Replication/Editor/Model/Extension/IStreamExtensionContext.h"
#include "Replication/Settings/ConcertStreamObjectAutoBindingRules.h"

namespace UE::ConcertClientSharedSlate
{
	FStreamExtenderBySettings::FStreamExtenderBySettings(TAttribute<const FConcertStreamObjectAutoBindingRules*> InReplicationSettingsAttribute)
		: ReplicationSettingsAttribute(MoveTemp(InReplicationSettingsAttribute))
	{}

	void FStreamExtenderBySettings::ExtendStream(UObject& ExtendedObject, ConcertSharedSlate::IStreamExtensionContext& Context)
	{
		const FConcertStreamObjectAutoBindingRules* Settings = ReplicationSettingsAttribute.Get();
		if (!ensure(Settings))
		{
			return;
		}
		Settings->AddDefaultPropertiesFromSettings(*ExtendedObject.GetClass(), [&ExtendedObject, &Context](FConcertPropertyChain&& PropertyChain)
		{
			Context.AddPropertyTo(ExtendedObject, MoveTemp(PropertyChain));
		});
		Settings->DefaultAddedSubobjectRules.MatchSubobjectsRecursively(ExtendedObject, [&ExtendedObject, &Context](UObject& AdditionalObject)
		{
			Context.AddAdditionalObject(AdditionalObject);
		});
	}
}
