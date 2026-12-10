// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaOutput.h"

#include "ProxyMediaOutput.generated.h"

#define UE_API MEDIAPROFILE_API


/**
 * A media output that redirect to another media output.
 */
UCLASS(MinimalAPI, BlueprintType)
class UProxyMediaOutput
	: public UMediaOutput
{
	GENERATED_BODY()

	UE_API UProxyMediaOutput();

private:

	/** Dynamic media output proxy. */
	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<UMediaOutput> DynamicProxy;

	/** Media output proxy. */
	UPROPERTY(EditAnywhere, Category = "Media Proxy")
	TObjectPtr<UMediaOutput> Proxy;

public:

	/**
	 * Get the media output proxy.
	 *
	 * @return The media output, or nullptr if not set.
	 */
	UE_API UMediaOutput* GetMediaOutput() const;

	/**
	 * Get the last element of the media output chain that is not a proxy media output.
	 *
	 * @return The media output, or nullptr if not set.
	 */
	UFUNCTION(BlueprintPure, Category = "Media Proxy")
	UE_API UMediaOutput* GetLeafMediaOutput() const;

	/**
	 * Is the media proxy has a valid proxy.
	 *
	 * @return true if the proxy is valid.
	 */
	UFUNCTION(BlueprintCallable, Category = "Media Proxy")
	UE_API bool IsProxyValid() const;

	/**
	 * Set the dynamic media output proxy.
	 *
	 * @param InProxy The proxy to use.
	 */
	UE_API void SetDynamicMediaOutput(UMediaOutput* InProxy);


#if WITH_EDITOR
	/**
	 * Set the media output proxy.
	 *
	 * @param InProxy The proxy to use.
	 */
	UE_API void SetMediaOutput(UMediaOutput* InProxy);
#endif

public:

	//~ UMediaOutput interface
	UE_API virtual bool Validate(FString& OutFailureReason) const override;
	UE_API virtual FIntPoint GetRequestedSize() const override;
	UE_API virtual EPixelFormat GetRequestedPixelFormat() const override;
	UE_API virtual EMediaCaptureConversionOperation GetConversionOperation(EMediaCaptureSourceType InSourceType) const override;

#if WITH_EDITOR
	UE_API virtual FString GetDescriptionString() const override;
	UE_API virtual void GetDetailsPanelInfoElements(TArray<FInfoElement>& OutInfoElements) const override;
#endif //WITH_EDITOR
	
protected:

	UE_API virtual UMediaCapture* CreateMediaCaptureImpl() override;

private:

	mutable bool bLeafMediaOutput;
	mutable bool bValidateGuard;
	mutable bool bRequestedSizeGuard;
	mutable bool bRequestedPixelFormatGuard;
	mutable bool bConfigurationTextGuard;
	mutable bool bGetInfoElementsGuard;
	mutable bool bCreateMediaCaptureImplGuard;
};

#undef UE_API
