// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CineAssemblyEditorSubsystem.h"

#include "CineAssembly.h"

void UCineAssemblyEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// OnAssemblyMetadataChanged is broadcast from the runtime module (UCineAssembly::SetMetadataAs*), which cannot depend on this editor-only subsystem.
	// The runtime module fires a native multicast, which we subscribe to and re-broadcast as a dynamic delegate
	OnAssemblyMetadataChangedHandle = UCineAssembly::OnAssemblyMetadataChanged().AddLambda([this](UCineAssembly* Assembly, const FString& Key)
		{
			OnAssemblyMetadataChanged.Broadcast(Assembly, Key);
		});
}

void UCineAssemblyEditorSubsystem::Deinitialize()
{
	UCineAssembly::OnAssemblyMetadataChanged().Remove(OnAssemblyMetadataChangedHandle);

	Super::Deinitialize();
}
