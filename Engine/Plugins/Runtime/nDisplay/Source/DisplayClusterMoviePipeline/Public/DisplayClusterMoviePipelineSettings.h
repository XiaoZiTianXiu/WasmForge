// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoviePipelineSetting.h"
#include "DisplayClusterRootActor.h"

#include "DisplayClusterMoviePipelineSettings.generated.h"

USTRUCT(Blueprintable)
struct FDisplayClusterMoviePipelineConfiguration
{
	GENERATED_BODY()

	// Reference to Display Cluster Root Actor
	// If not set, the first available in the scene will be set.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "DC Root Actor"))
	TSoftObjectPtr<ADisplayClusterRootActor> DCRootActor;

	// Container with DCRA instance class:
	// for using multiple instances of DCRA of the same class in multiple scenes.
	// Set from DCRootActor whenever that actor is loaded (on edit, load, save and render setup). When DCRootActor doesn't
	// resolve (e.g. rendering another map), the first stage of this class in the rendered world is used.
	UPROPERTY(meta = (PythonReadWrite))
	TSoftClassPtr<ADisplayClusterRootActor> DCRootActorClass;

	// Render with nDisplay viewport resolutions.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	bool bUseViewportResolutions = true;

	// Render all viewports
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	bool bRenderAllViewports = true;

	// Render only viewports from this list.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "Allowed Viewport Names List", EditCondition = "!bRenderAllViewports && DCRootActor != nullptr"))
	TArray<FString> AllowedViewportNamesList;
};

/**
 * nDisplay settings for MoviePipeline
 */
UCLASS(Blueprintable)
class DISPLAYCLUSTERMOVIEPIPELINE_API UDisplayClusterMoviePipelineSettings : public UMoviePipelineSetting
{
	GENERATED_BODY()

public:
	/**
	 * return a pointer to the specified DCRA from the current world
	 */
	ADisplayClusterRootActor* GetRootActor(const UWorld* InWorld) const;

	/**
	* Collect viewport names for rendering
	* 
	* @param InWorld       - World for render
	* @param OutViewports  - [Out] list of viewports to render in MoviewPipeline
	* @param OutViewportResolutions - [Out] list of viewports dimensions
	* 
	 * return true if is whether it populated 1 or more viewports in the given array.
	 */
	bool GetViewports(const UWorld* InWorld, TArray<FString>& OutViewports, TArray<FIntPoint>& OutViewportResolutions) const;

	/**
	 * Sets Configuration.DCRootActorClass to the class of Configuration.DCRootActor when that actor is loaded and the
	 * stored class differs. Leaves the class unchanged when the actor isn't loaded or isn't set.
	 * @return true if the class changed.
	 */
	bool SyncRootActorClass();

	/** SyncRootActorClass for any root actor reference and class pair (shared with the Movie Render Graph nodes). */
	static bool SyncRootActorClass(const TSoftObjectPtr<ADisplayClusterRootActor>& InRootActor, TSoftClassPtr<ADisplayClusterRootActor>& InOutRootActorClass);

	// Begin UObject
	virtual void PostLoad() override;
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;
	// End UObject

#if WITH_EDITOR
	virtual FText GetDisplayText() const override { return NSLOCTEXT("MovieRenderPipeline", "DisplayClusterSettingDisplayName", "nDisplay"); }

	// Begin UObject
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	// End UObject
#endif

protected:
	virtual bool IsValidOnShots() const override { return true; }
	virtual bool IsValidOnPrimary() const override { return true; }

	// Begin UMoviePipelineSetting
	virtual void SetupForPipelineImpl(UMoviePipeline* InPipeline) override;
	virtual void OnSetupForShotImpl(UMoviePipelineExecutorShot* InShot) override;
	// End UMoviePipelineSetting

public:
	// Reference to Display Cluster Root Actor
	// If not set, the first available in the scene will be set.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay", meta = (DisplayName = "nDisplay"))
	FDisplayClusterMoviePipelineConfiguration Configuration;
};
