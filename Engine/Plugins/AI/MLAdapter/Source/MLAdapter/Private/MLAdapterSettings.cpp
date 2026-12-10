// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLAdapterSettings.h"

#define GET_CONFIG_VALUE(a) (GetDefault<UMLAdapterSettings>()->a)

UMLAdapterSettings::UMLAdapterSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultAgentClass = UMLAdapterAgent::StaticClass();
	ManagerClass = UMLAdapterManager::StaticClass();
	SessionClass = UMLAdapterSession::StaticClass();
}

TSubclassOf<UMLAdapterManager> UMLAdapterSettings::GetManagerClass()
{
	const FSoftClassPath LocalClassName = GET_CONFIG_VALUE(ManagerClass);
	TSubclassOf<UMLAdapterManager> LocalClass = LocalClassName.TryLoadClass<UMLAdapterManager>();
	return LocalClass;
}

TSubclassOf<UMLAdapterSession> UMLAdapterSettings::GetSessionClass()
{
	const FSoftClassPath LocalClassName = GET_CONFIG_VALUE(SessionClass);
	TSubclassOf<UMLAdapterSession> LocalClass = LocalClassName.TryLoadClass<UMLAdapterSession>();
	return LocalClass;
}

TSubclassOf<UMLAdapterAgent> UMLAdapterSettings::GetAgentClass()
{
	const FSoftClassPath LocalClassName = GET_CONFIG_VALUE(DefaultAgentClass);
	TSubclassOf<UMLAdapterAgent> LocalClass = LocalClassName.TryLoadClass<UMLAdapterAgent>();
	return LocalClass;
}

#if WITH_EDITOR
void UMLAdapterSettings::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = (PropertyChangedEvent.Property != NULL) ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UMLAdapterSettings, ManagerClass))
	{
		UMLAdapterManager::RecreateManagerInstance();
	}
}
#endif // WITH_EDITOR

#undef GET_CONFIG_VALUE