// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Editor/Model/PropertySource/SelectPropertyFromUClassModel.h"

#include "ConcertLogGlobal.h"
#include "Replication/Editor/Model/PropertySource/ReplicatablePropertySource.h"

namespace UE::ConcertClientSharedSlate
{
	void FSelectPropertyFromUClassModel::ProcessPropertySource(
		const ConcertSharedSlate::FPropertySourceContext& Context,
		TFunctionRef<void(const ConcertSharedSlate::IPropertySource& Model)> Processor
		) const
	{
		UClass* LoadedClass = Context.Class.TryLoadClass<UObject>();
		UE_CLOGF(!LoadedClass, LogConcert, Warning, "Could not resolve class %ls. Properties will not be available.", *Context.Class.ToString());
		
		FReplicatablePropertySource PropertySource(LoadedClass);
		Processor(PropertySource);
	}
}