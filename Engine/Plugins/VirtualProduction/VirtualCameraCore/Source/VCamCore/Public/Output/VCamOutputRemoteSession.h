// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VCamOutputProviderBase.h"
#include "ImageProviders/RemoteSessionMediaOutput.h"
#include "IRemoteSessionRole.h"
#include "RemoteSession.h"
#include "VCamOutputRemoteSession.generated.h"

UCLASS(meta = (DisplayName = "Unreal Remote Output Provider"))
class VCAMCORE_API UVCamOutputRemoteSession : public UVCamOutputProviderBase
{
	GENERATED_BODY()
public:
	
	/** Network port number - change this only if connecting multiple RemoteSession devices to the same PC */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Output")
	int32 PortNumber = IRemoteSessionModule::kDefaultPort;

	UE_DEPRECATED(5.7, "Using composure as an output provider is no longer supported. You can specify a final render target directly on the output provider.")
	UPROPERTY()
	int32 FromComposureOutputProviderIndex_DEPRECATED = INDEX_NONE;

	UVCamOutputRemoteSession();

	//~ Begin UVCamOutputProviderBase Interface
	virtual void Initialize() override;
	virtual void Deinitialize() override;
	virtual void OnActivate() override;
	virtual void OnDeactivate() override;
	virtual void Tick(const float DeltaTime) override;
	//~ End UVCamOutputProviderBase Interface

#if WITH_EDITOR
	//~ Begin UObject Interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject Interface
#endif

protected:

	UPROPERTY(Transient)
	TObjectPtr<URemoteSessionMediaOutput> MediaOutput = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<URemoteSessionMediaCapture> MediaCapture = nullptr;

private:
	
	TSharedPtr<IRemoteSessionUnmanagedRole> RemoteSessionHost;
	FHitResult LastViewportTouchResult;
	bool bUsingDummyUMG = false;

	void CreateRemoteSession();
	void DestroyRemoteSession();

	void OnRemoteSessionChannelChange(IRemoteSessionRole* Role, TWeakPtr<IRemoteSessionChannel> Channel, ERemoteSessionChannelChange Change);
	void OnImageChannelCreated(TWeakPtr<IRemoteSessionChannel> Instance);
	void OnInputChannelCreated(TWeakPtr<IRemoteSessionChannel> Instance);
	void OnTouchEventOutsideUMG(const FVector2D& InViewportPosition);

	bool DeprojectScreenToWorld(const FVector2D& InScreenPosition, FVector& OutWorldPosition, FVector& OutWorldDirection) const;
};
