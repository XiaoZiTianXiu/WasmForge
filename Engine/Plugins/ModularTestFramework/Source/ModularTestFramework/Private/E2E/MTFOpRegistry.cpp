// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFOpRegistry.h"

#include "E2E/MTFOpTransport.h"
#include "Engine/World.h"

#if WITH_EDITOR
#include "Editor.h"
#endif

UWorld* UMTFServerOpHandler::GetHandlerWorld() const
{
	// Proxy mode: controller has no world for the target process; ops will be shipped over
	// the wire, so any pre-dispatch helper that resolves handles locally must get null rather
	// than silently targeting the editor world.
	if (IsProxyMode())
	{
		return nullptr;
	}
	// Staged: return whatever the weak ptr resolves to (null if PIE world got torn down;
	// caller must handle). Un-staged (worker-process handler that never had SetHandlerWorld
	// called): fall back to GWorld, the sole game world on -game / -server.
	if (bHandlerWorldStaged)
	{
		return HandlerWorld.Get();
	}
	return GWorld;
}

void UMTFServerOpHandler::SetHandlerWorld(UWorld* InWorld)
{
	HandlerWorld = InWorld;
	bHandlerWorldStaged = true;
}

void UMTFServerOpHandler::ConfigureAsProxy(TPimplPtr<FMTFOpTransport> InTransport)
{
	Transport = MoveTemp(InTransport);
}

void UMTFServerOpHandler::ClearTransport()
{
	Transport.Reset();
}

UWorld* UMTFClientOpHandler::GetHandlerWorld() const
{
	if (IsProxyMode())
	{
		return nullptr;
	}
	if (bHandlerWorldStaged)
	{
		return HandlerWorld.Get();
	}
	return GWorld;
}

void UMTFClientOpHandler::SetHandlerWorld(UWorld* InWorld)
{
	HandlerWorld = InWorld;
	bHandlerWorldStaged = true;
}

void UMTFClientOpHandler::ConfigureAsProxy(TPimplPtr<FMTFOpTransport> InTransport)
{
	Transport = MoveTemp(InTransport);
}

void UMTFClientOpHandler::ClearTransport()
{
	Transport.Reset();
}

UWorld* UMTFEditorOpHandler::GetEditorWorld() const
{
#if WITH_EDITOR
	if (GEditor != nullptr)
	{
		return GEditor->GetEditorWorldContext(/*bEnsureIsGWorld=*/false).World();
	}
#endif

	return nullptr;
}
