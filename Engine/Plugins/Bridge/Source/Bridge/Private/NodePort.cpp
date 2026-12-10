// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NodePort.h"
#include "Misc/FileHelper.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NodePort)


UNodePort::UNodePort(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

FString UNodePort::GetNodePort()
{
	FString NodePort;
	if (FFileHelper::LoadFileToString(NodePort, *PortFilePath))
	{
		return NodePort;
	}

	return TEXT("0");
}

bool UNodePort::IsNodeRunning()
{
	return true;
}

