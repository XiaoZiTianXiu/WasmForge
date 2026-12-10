// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"
#include "WorkspaceViewportSceneDescription.h"

class FAdvancedPreviewScene;
class UWorkspaceViewportSceneDescription;

namespace UE::Workspace
{
	class IWorkspaceEditor;

	class IWorkspaceViewportController
	{
	public:
		virtual ~IWorkspaceViewportController() = default;

		class FViewportContext : public FGCObject
		{
		public:
			FAdvancedPreviewScene* PreviewScene;
			TObjectPtr<UObject> OutlinerObject;
			TObjectPtr<UWorkspaceViewportSceneDescription> SceneDescription;

			TWeakPtr<IWorkspaceEditor> WorkspaceEditor;

			// FGCObject interface
			virtual FString GetReferencerName() const override { return TEXT("IWorkspaceViewportController::FViewportContext"); }
			virtual void AddReferencedObjects(FReferenceCollector& Collector) override
			{
				Collector.AddReferencedObject(OutlinerObject);
				Collector.AddReferencedObject(SceneDescription);
			}
		};
		
		virtual void OnEnter(const FViewportContext& InContext) = 0;
		virtual void OnExit(FAdvancedPreviewScene* PreviewScene) = 0;
	};

	// Owning: registrations outlive the temporaries every call site passes
	using FWorkspaceViewportControllerFactory = TFunction<TUniquePtr<IWorkspaceViewportController>()>;
}
