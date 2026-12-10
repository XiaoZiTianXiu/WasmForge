// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UI/CompositeEditorPanelWorld.h"

#include "CompositeActor.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace CompositeEditorPanelWorld
{
	static TAutoConsoleVariable<bool> CVarReflectPIEWorld(
		TEXT("Composite.Editor.ReflectPIEWorld"),
		true,
		TEXT("When true (default), the Composure panel reflects and edits the Play-In-Editor world's composite actors while PIE is running.\n")
		TEXT("When false, the panel always targets the editor world."),
		ECVF_Default);

	bool IsReflectPIEWorldEnabled()
	{
		return CVarReflectPIEWorld.GetValueOnGameThread();
	}

	UWorld* GetEditorWorld()
	{
		return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	}

	UWorld* ResolvePanelWorld()
	{
		if (!GEditor)
		{
			return nullptr;
		}

		const bool bPIEActive = GEditor->PlayWorld != nullptr;

		if (IsReflectPIEWorldEnabled() && bPIEActive)
		{
			return GEditor->PlayWorld;
		}

		return GetEditorWorld();
	}

	TArray<TWeakObjectPtr<ACompositeActor>> RemapCompositeActors(const TArray<ACompositeActor*>& InActors, bool bToPIE)
	{
		TArray<TWeakObjectPtr<ACompositeActor>> Result;
		Result.Reserve(InActors.Num());

		for (ACompositeActor* Actor : InActors)
		{
			if (!IsValid(Actor))
			{
				continue;
			}

			AActor* Counterpart = bToPIE ? EditorUtilities::GetSimWorldCounterpartActor(Actor)
			                             : EditorUtilities::GetEditorWorldCounterpartActor(Actor);
			if (ACompositeActor* MappedActor = Cast<ACompositeActor>(Counterpart))
			{
				Result.Add(MappedActor);
			}
		}

		return Result;
	}
}
