// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Common/AssetPreview/IUAFAssetViewportTimelinePreview.h"
#include "Common/AssetPreview/Extensions/IUAFRootMotionPreviewProvider.h"
#include "Common/AssetPreview/Extensions/IUAFViewportCameraController.h"

class UAnimSingleNodeInstance;
class UDebugSkelMeshComponent;


namespace UE::UAF::Editor
{


/**
 * Experimental. May be removed / relocated whenever we switch to the future generic content browser IAssetPreviewCustomization API.
 *
 * Factory for Anim Sequence Asset Preview widgets
 */
struct FAnimSequenceAssetPreviewFactory : public FUAFAssetPreviewFactory
{
public:

	//~ Begin FUAFAssetPreviewFactory Interface
	virtual TSharedRef<IUAFAssetPreview> CreateAssetPreviewWidget(TSharedPtr<FAssetEditorToolkit> InAssetEditorToolkit, const FAssetData& InAssetData) const override;
	virtual const UStruct* GetPreviewType() const override;
	//~ End FUAFAssetPreviewFactory Interface
};

/**
 * Experimental. May be removed / relocated whenever we switch to the future generic content browser IAssetPreviewCustomization API.
 *
 * Preview widget for anim sequences. 
 * 
 * @TODO: Currently uses AnimInstance backing for internal impl. Consider switching backing.
 * Alternatively, may be acceptable to keep this backing should we become used outside of UAF.
 * On the tech-dev side we already have UAFGraphAssetPreview.
 */
class SAnimSequenceAssetPreview
	: public IUAFAssetViewportTimelinePreview
	, public IUAFViewportCameraController
	, public IUAFRootMotionPreviewProvider
{
public:

	//~ Begin IUAFAssetPreview Interface
	virtual const UStruct* GetAssetPreviewType() const override;
	//~ End IUAFAssetPreview Interface

protected:

	//~ Begin IUAFAssetPreview Interface
	virtual bool OnSameTypeAssetSelected(const FAssetData& InAssetData) override;
	//~ End IUAFAssetPreview Interface

	//~ Begin IUAFAssetViewportPreview Interface
	virtual void OnCustomizePreviewScene(FAdvancedPreviewScene& InPreviewScene, FEditorViewportClient& InEditorViewportClient) override;
	//~ End IUAFAssetViewportPreview Interface

	//~ Begin IUAFAssetViewportTimelinePreview Interface
	virtual void RegisterExtensions(TArray<TSharedRef<IUAFPreviewExtension>>& OutExtensions) override;

	virtual bool IsPlaying() const override;
	virtual bool IsReverse() const override;
	virtual bool IsLooping() const override;
	virtual float GetCurrentTime() const override;
	virtual float GetLength() const override;
	virtual float GetPlayRate() const override;

	virtual void SetPlaying(bool bPlay) override;
	virtual void SetReverse(bool bReverse) override;
	virtual void SetLooping(bool bLoop) override;
	virtual void SetCurrentTime(float Time) override;
	virtual void SetPlayRate(float Rate) override;
	virtual void StepForward() override;
	virtual void StepBackward() override;

	virtual float GetSamplingFrameRate() const override;

	virtual void SetPreviewFloorVisible(bool bVisible) override;
	//~ End IUAFAssetViewportTimelinePreview Interface

	//~ Begin IUAFViewportCameraController Interface
	virtual FVector GetTrackedActorLocation() const override;
	virtual FVector GetCameraLocation() const override;
	virtual void SetCameraLocation(FVector InLocation) override;
	//~ End IUAFViewportCameraController Interface

	//~ Begin IUAFRootMotionPreviewProvider Interface
	virtual void GetTrajectorySamples(TArray<FUAFTrajectoryPreviewSample>& OutSamples) const override;
	virtual FTransform GetRootMotionReferenceTransform() const override;
	virtual FVector GetCurrentRootLocation() const override;
	virtual bool DoesCurrentAssetHaveRootMotion() const override;
	virtual void ConsumeRootMotion() override;
	virtual void ResetPreviewTransform() override;
	virtual void SetRootMotionMode(EUAFRootMotionPreviewMode Mode) override;
	//~ End IUAFRootMotionPreviewProvider Interface

private:

	/** Returns the active anim instance, or nullptr if no preview is bound. */
	UAnimSingleNodeInstance* GetPreviewInstance() const;

	/** Skeletal preview component, lifetime maintained by PreviewScene. */
	UDebugSkelMeshComponent* PreviewComponent = nullptr;

	/** Cached trajectory samples. */
	TArray<FUAFTrajectoryPreviewSample> CachedTrajectorySamples;
};


} // namespace UE::UAF::Editor
