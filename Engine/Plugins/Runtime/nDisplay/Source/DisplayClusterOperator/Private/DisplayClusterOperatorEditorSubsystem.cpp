// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterOperatorEditorSubsystem.h"

#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptErrors.h"
#include "IDisplayClusterOperator.h"
#include "IDisplayClusterOperatorViewModel.h"

#include "Editor.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"

namespace UE::DisplayClusterOperator::Private
{
	/** The live In-Camera VFX panel tab, or null if the panel is closed or there is no editor UI */
	TSharedPtr<SDockTab> FindOperatorPanelTab()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return nullptr;
		}

		return FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(IDisplayClusterOperator::GetOperatorTabId()));
	}

	/** Whether the panel accepts RootActor: a live stage of the editor world, or one the panel lists as a level instance */
	bool IsStageOfEditedLevel(ADisplayClusterRootActor* RootActor)
	{
		if (!IsValid(RootActor) || RootActor->IsTemplate())
		{
			return false;
		}

		const UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (EditorWorld != nullptr && RootActor->GetWorld() == EditorWorld)
		{
			return true;
		}

		TArray<ADisplayClusterRootActor*> LevelInstances;
		IDisplayClusterOperator::Get().GetRootActorLevelInstances(LevelInstances);
		return LevelInstances.Contains(RootActor);
	}
}

void UDisplayClusterOperatorEditorSubsystem::OpenOperatorPanel(ADisplayClusterRootActor* RootActor)
{
	using namespace UE::DisplayClusterOperator::Private;

	if (RootActor != nullptr && !IsStageOfEditedLevel(RootActor))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(
			TEXT("OpenOperatorPanel: %s isn't a stage of the level being edited (it is in world %s); the In-Camera VFX panel only shows stages placed in the editor world"),
			*RootActor->GetActorNameOrLabel(), *GetNameSafe(RootActor->GetWorld())));
		return;
	}

	if (!FSlateApplication::IsInitialized())
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("OpenOperatorPanel: the editor has no UI (Slate isn't initialized), so the In-Camera VFX panel can't open"));
		return;
	}

	// Spawning the panel selects the level's first stage, so the requested stage is set afterwards
	const TSharedPtr<SDockTab> PanelTab = FGlobalTabmanager::Get()->TryInvokeTab(FTabId(IDisplayClusterOperator::GetOperatorTabId()));
	if (!PanelTab.IsValid())
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("OpenOperatorPanel: the In-Camera VFX tab failed to open"));
		return;
	}

	if (RootActor != nullptr)
	{
		IDisplayClusterOperator::Get().GetOperatorViewModel()->SetRootActor(RootActor);
	}
}

void UDisplayClusterOperatorEditorSubsystem::CloseOperatorPanel()
{
	if (const TSharedPtr<SDockTab> PanelTab = UE::DisplayClusterOperator::Private::FindOperatorPanelTab())
	{
		PanelTab->RequestCloseTab();
	}
}

bool UDisplayClusterOperatorEditorSubsystem::IsOperatorPanelOpen()
{
	return UE::DisplayClusterOperator::Private::FindOperatorPanelTab().IsValid();
}

ADisplayClusterRootActor* UDisplayClusterOperatorEditorSubsystem::GetOperatorRootActor()
{
	if (!IsOperatorPanelOpen())
	{
		return nullptr;
	}

	return IDisplayClusterOperator::Get().GetOperatorViewModel()->GetRootActor();
}

TArray<FName> UDisplayClusterOperatorEditorSubsystem::GetOperatorDrawerIds()
{
	return IDisplayClusterOperator::Get().GetRegisteredDrawerIds();
}

void UDisplayClusterOperatorEditorSubsystem::OpenOperatorDrawer(FName DrawerId)
{
	if (!IsOperatorPanelOpen())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(
			TEXT("OpenOperatorDrawer: the In-Camera VFX panel isn't open; open it with open_operator_panel before opening drawer %s"), *DrawerId.ToString()));
		return;
	}

	IDisplayClusterOperator& Operator = IDisplayClusterOperator::Get();
	const TArray<FName> DrawerIds = Operator.GetRegisteredDrawerIds();
	if (DrawerId.IsNone() || !DrawerIds.Contains(DrawerId))
	{
		const FString KnownIds = FString::JoinBy(DrawerIds, TEXT(", "), [](const FName& Id) { return Id.ToString(); });
		UE::DisplayCluster::Script::RaiseError(FString::Printf(
			TEXT("OpenOperatorDrawer: unknown drawer '%s'; the panel's drawers are: %s"), *DrawerId.ToString(), KnownIds.IsEmpty() ? TEXT("(none)") : *KnownIds));
		return;
	}

	Operator.OpenDrawer(DrawerId);
}

bool UDisplayClusterOperatorEditorSubsystem::IsOperatorDrawerOpen(FName DrawerId)
{
	return IsOperatorPanelOpen() && IDisplayClusterOperator::Get().IsDrawerOpen(DrawerId);
}

void UDisplayClusterOperatorEditorSubsystem::CloseOperatorDrawers()
{
	IDisplayClusterOperator::Get().ForceDismissDrawers();
}
