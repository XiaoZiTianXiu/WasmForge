// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetworkPredictionExtrasModule.h"
#include "Misc/CoreDelegates.h"
#include "MockRootMotionSourceObject.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Editor/EditorEngineDelegates.h"
#endif


#define LOCTEXT_NAMESPACE "FNetworkPredictionModule"

class FNetworkPredictionExtrasModule : public INetworkPredictionExtrasModule
{
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	FDelegateHandle PieHandle;
	FDelegateHandle PostEngineInitHandle;
};

void FNetworkPredictionExtrasModule::StartupModule()
{
	PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
	{
		UMockRootMotionSourceClassMap::InitSingleton();
	});

#if WITH_EDITOR
	PieHandle = UE::Editor::PIE::OnPreBegin.AddLambda([this](const bool bBegan)
	{
		UMockRootMotionSourceClassMap::BuildClassMap();
	});

#endif
}


void FNetworkPredictionExtrasModule::ShutdownModule()
{
	FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
	PostEngineInitHandle.Reset();

#if WITH_EDITOR
	UE::Editor::PIE::OnPreBegin.Remove(PieHandle);
	PieHandle.Reset();
#endif
}

IMPLEMENT_MODULE( FNetworkPredictionExtrasModule, NetworkPredictionExtras )
#undef LOCTEXT_NAMESPACE

