// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprint/TG_AsyncTask.h"

#include "TextureGraphEngine.h"
#include "Blueprint/TG_AsyncTaskManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_AsyncTask)


UTG_AsyncTask::UTG_AsyncTask(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UTG_AsyncTask::RegisterWithTGAsyncTaskManger()
{
	FTG_AsyncTaskManager::GetInstance().RegisterTask(this);
}

void UTG_AsyncTask::SetReadyToDestroy()
{
	UBlueprintAsyncActionBase::SetReadyToDestroy();
	FTG_AsyncTaskManager::GetInstance().UnRegisterTask(this);
}

void UTG_AsyncTask::Activate()
{
	TextureGraphEngine::SetRunEngine();
}
