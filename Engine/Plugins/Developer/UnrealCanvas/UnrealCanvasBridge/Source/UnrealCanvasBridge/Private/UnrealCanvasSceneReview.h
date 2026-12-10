// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UnrealCanvasSceneReview.generated.h"

class SWebBrowser;

namespace UE::UnrealCanvasBridge::Private::SceneReview
{
	struct FPresenter;
	struct FAssetIndicators;
}

/** Registers asset indicators before Content Browser views are created, independently of Unreal Canvas panel lifetime. */
UCLASS()
class UUnrealCanvasAssetReviewSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void RegisterPresenter(UE::UnrealCanvasBridge::Private::SceneReview::FPresenter* Presenter);
	void UnregisterPresenter(UE::UnrealCanvasBridge::Private::SceneReview::FPresenter* Presenter);
	void RefreshIndicators();

private:
	TSharedPtr<UE::UnrealCanvasBridge::Private::SceneReview::FAssetIndicators> Indicators;
};

/**
 * Shows agent review requests from the Unreal Canvas web UI as badges, colored outlines and a feedback
 * card in the Level Editor viewports. Presentation only: world assets and editor selection are
 * never modified. Owned by the Unreal Canvas panel that hosts the originating browser.
 */
class FUnrealCanvasSceneReview : public TSharedFromThis<FUnrealCanvasSceneReview>
{
public:
	explicit FUnrealCanvasSceneReview(TSharedPtr<SWebBrowser> Browser);
	~FUnrealCanvasSceneReview();

	/** Consumes a console message carrying the PageSceneReviewPrefix prefix. Returns false for any other message. */
	bool HandleConsoleMessage(const FString& Message);

	/** Handles one protocol message from the web UI. Safe to call from any thread. */
	void HandleJson(const FString& Json);

private:
	TUniquePtr<UE::UnrealCanvasBridge::Private::SceneReview::FPresenter> Presenter;
};

/** Script binding for scene review messages. UObject bindings work in both WebKit and CEF; console callbacks do not. */
UCLASS()
class UUnrealCanvasSceneReviewBinding : public UObject
{
	GENERATED_BODY()

public:
	TFunction<void(const FString&)> Handler;

	UFUNCTION()
	void SendMessage(const FString& Json)
	{
		if (Handler)
		{
			Handler(Json);
		}
	}
};
