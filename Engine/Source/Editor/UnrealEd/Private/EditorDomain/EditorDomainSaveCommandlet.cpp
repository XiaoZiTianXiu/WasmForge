// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commandlets/EditorDomainSaveCommandlet.h"

#include "EditorDomainSave.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorDomainSaveCommandlet)

UEditorDomainSaveCommandlet::UEditorDomainSaveCommandlet(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

int32 UEditorDomainSaveCommandlet::Main(const FString& CmdLineParams)
{
	FEditorDomainSaveServer Server;
	return Server.Run();
}
