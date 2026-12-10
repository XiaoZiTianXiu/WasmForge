// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/NonNullPointer.h"
#include "WorkflowOrientedApp/WorkflowCentricApplication.h"

class FAnimationViewportClient;
class IPersonaToolkit;
class IPersonaViewport;
class UAbstractSkeletonLabelBinding;
class UAbstractSkeletonSetBinding;

namespace UE::UAF::Editor
{
	class SSetsSkeletonTree;
	class SSetsAttributesList;
	class SSetBinding;

	class FSetBindingEditor : public FWorkflowCentricApplication
	{
	public:
		virtual ~FSetBindingEditor();
		
		void InitEditor(TNonNullPtr<UAbstractSkeletonSetBinding> InSetBinding, const TSharedPtr<IToolkitHost> InToolkitHost);
		
		// Begin FWorkflowCentricApplication
		virtual void RegisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;
		virtual void UnregisterTabSpawners(const TSharedRef<class FTabManager>& TabManager) override;
		virtual void CreateEditorModeManager() override;
		virtual FText GetToolkitToolTipText() const override;
		virtual FName GetToolkitFName() const override;
		virtual FText GetBaseToolkitName() const override;
		virtual FString GetWorldCentricTabPrefix() const override;
		virtual FLinearColor GetWorldCentricTabColorScale() const override { return {}; }
		// End FWorkflowCentricApplication

	private:
		void ExtendToolbar();
		void OnViewportCreated(const TSharedRef<IPersonaViewport>& InPersonaViewport);
		void UpdateBoneColourOverrides() const;

		TObjectPtr<UAbstractSkeletonSetBinding> SetBinding;

		TSharedPtr<IPersonaToolkit> PersonaToolkit;

		TSharedPtr<SSetsSkeletonTree> SkeletonTreeWidget;

		TSharedPtr<SSetsAttributesList> AttributesListWidget;

		TSharedPtr<SSetBinding> SetBindingWidget;

		FDelegateHandle OnSkeletonChangedDelegateHandle;
		FDelegateHandle BindingsChangedHandle;
		TWeakPtr<FAnimationViewportClient> WeakViewportClient;
	};

}
