// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IPersonaEditorModeManager.h"

#include "ContextObjectStore.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "SEditorViewport.h"
#include "Slate/SceneViewport.h"
#include "Selection.h"
#include "WidgetFocusUtils.h"
#include "Widgets/SViewport.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IPersonaEditorModeManager)

IPersonaEditorModeManager* UPersonaEditorModeManagerContext::GetPersonaEditorModeManager() const
{
	return ModeManager;
}

bool UPersonaEditorModeManagerContext::GetCameraTarget(FSphere& OutTarget) const
{
	check(ModeManager);
	return ModeManager->GetCameraTarget(OutTarget);
}

void UPersonaEditorModeManagerContext::GetOnScreenDebugInfo(TArray<FText>& OutDebugText) const
{
	check(ModeManager);
	return ModeManager->GetOnScreenDebugInfo(OutDebugText);
}

void UPersonaEditorModeManagerContext::EnablePendingFocusInViewport(const bool bInEnable)
{
	if (!PendingViewportFocus)
	{
		if (!bInEnable)
		{
			return;
		}
		PendingViewportFocus = MakeShared<FPendingWidgetFocus>(FPendingWidgetFocus::MakeNoTextEdit());
	}

	PendingViewportFocus->Enable(bInEnable);
}

void UPersonaEditorModeManagerContext::SetPendingFocusInViewport() const
{
	if (PendingViewportFocus)
	{
		PendingViewportFocus->SetPendingFocusIfNeeded(GetViewportFocusWidget());
	}
}

void UPersonaEditorModeManagerContext::ResetPendingFocusInViewport() const
{
	if (PendingViewportFocus)
	{
		PendingViewportFocus->ResetPendingFocus();
	}
}

TSharedPtr<SWidget> UPersonaEditorModeManagerContext::GetViewportFocusWidget() const
{
	const IPersonaEditorModeManager* PersonaEditorModeManager = GetPersonaEditorModeManager();
	if (!PersonaEditorModeManager)
	{
		return nullptr;
	}

	const FEditorViewportClient* ViewportClient = PersonaEditorModeManager->GetHoveredViewportClient();
	if (!ViewportClient)
	{
		ViewportClient = PersonaEditorModeManager->GetFocusedViewportClient();
	}
	if (!ViewportClient)
	{
		return nullptr;
	}

	const TSharedPtr<SEditorViewport> EditorViewport = ViewportClient->GetEditorViewportWidget();
	if (!EditorViewport)
	{
		return nullptr;
	}

	const TSharedPtr<FSceneViewport> SceneViewport = EditorViewport->GetSceneViewport();
	if (!SceneViewport)
	{
		return nullptr;
	}

	const TWeakPtr<SViewport>& WeakViewportWidget = SceneViewport->GetViewportWidget();
	const TSharedPtr<SViewport> ViewportWidget = WeakViewportWidget.IsValid() ? WeakViewportWidget.Pin() : nullptr;
	return ViewportWidget ? ViewportWidget->GetContent() : nullptr;
}

IPersonaEditorModeManager::IPersonaEditorModeManager()
{
	UModeManagerInteractiveToolsContext* ToolsContext = GetInteractiveToolsContext();
	UContextObjectStore* ContextObjectStore = ToolsContext->ContextObjectStore;
	ContextObjectStore->AddContextObject(PersonaModeManagerContext.Get());

	SelectionSet = NewObject<UTypedElementSelectionSet>(GetTransientPackage(), NAME_None, RF_Transactional);

	// Support legacy USelections
	ActorSet->SetElementSelectionSet(SelectionSet);
	ComponentSet->SetElementSelectionSet(SelectionSet);
	ObjectSet->SetElementSelectionSet(SelectionSet);
}

IPersonaEditorModeManager::~IPersonaEditorModeManager()
{
	UContextObjectStore* ContextObjectStore = GetInteractiveToolsContext()->ContextObjectStore;
	ContextObjectStore->RemoveContextObject(PersonaModeManagerContext.Get());
}

void IPersonaEditorModeManager::AddReferencedObjects(FReferenceCollector& Collector)
{
	FAssetEditorModeManager::AddReferencedObjects(Collector);
	Collector.AddReferencedObject(PersonaModeManagerContext);
	Collector.AddReferencedObject(SelectionSet);
}

UTypedElementSelectionSet* IPersonaEditorModeManager::GetEditorSelectionSet() const
{
	return SelectionSet.Get();
}
