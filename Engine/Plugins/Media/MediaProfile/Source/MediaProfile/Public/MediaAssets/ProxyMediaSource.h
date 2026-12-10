// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaSource.h"

#include "ProxyMediaSource.generated.h"

#define UE_API MEDIAPROFILE_API


/**
 * A media source that redirects to another media source.
 */
UCLASS(MinimalAPI, BlueprintType)
class UProxyMediaSource
	: public UMediaSource
{
	GENERATED_BODY()

	UE_API UProxyMediaSource();

private:

	/** Cached media source proxy. */
	UPROPERTY(Transient, DuplicateTransient)
	TObjectPtr<UMediaSource> DynamicProxy;

	/** Media source proxy. */
	UPROPERTY(EditAnywhere, Category="Media Proxy")
	TObjectPtr<UMediaSource> Proxy;

public:

	/**
	 * Get the media source proxy.
	 *
	 * @return The media source, or nullptr if not set.
	 */
	UE_API UMediaSource* GetMediaSource() const;

	/**
	 * Get the last element of the media source chain that is not a proxy media source.
	 *
	 * @return The media source, or nullptr if not set.
	 */
	UE_API UMediaSource* GetLeafMediaSource() const;

	/**
	 * Is the media proxy has a valid proxy.
	 *
	 * @return true if the proxy is valid.
	 */
	UFUNCTION(BlueprintCallable, Category = "Media Proxy")
	UE_API bool IsProxyValid() const;

	/**
	 * Set the dynamic media source proxy.
	 * 
	 * @param InProxy The proxy to use.
	 */
	UE_API void SetDynamicMediaSource(UMediaSource* InProxy);

#if WITH_EDITOR
	/**
	 * Set the media source proxy.
	 *
	 * @param InProxy The proxy to set.
	 */
	UE_API void SetMediaSource(UMediaSource* InProxy);
#endif

public:

	//~ UMediaSource interface

	UE_API virtual FString GetUrl() const override;
	UE_API virtual bool Validate() const override;

#if WITH_EDITOR
	UE_API virtual FString GetDescriptionString() const override;
	UE_API virtual void GetDetailsPanelInfoElements(TArray<FInfoElement>& OutInfoElements) const override;
#endif //WITH_EDITOR
	
public:

	//~ IMediaOptions interface

	UE_API virtual bool GetMediaOption(const FName& Key, bool DefaultValue) const override;
	UE_API virtual double GetMediaOption(const FName& Key, double DefaultValue) const override;
	UE_API virtual int64 GetMediaOption(const FName& Key, int64 DefaultValue) const override;
	UE_API virtual FString GetMediaOption(const FName& Key, const FString& DefaultValue) const override;
	UE_API virtual FText GetMediaOption(const FName& Key, const FText& DefaultValue) const override;
	UE_API virtual TSharedPtr<IMediaOptions::FDataContainer, ESPMode::ThreadSafe> GetMediaOption(const FName& Key, const TSharedPtr<FDataContainer, ESPMode::ThreadSafe>& DefaultValue) const override;
	UE_API virtual bool HasMediaOption(const FName& Key) const override;

private:

	mutable bool bUrlGuard;
	mutable bool bValidateGuard;
	mutable bool bConfigurationTextGuard;
	mutable bool bGetInfoElementsGuard;
	mutable bool bLeafMediaSource;
	mutable bool bMediaOptionGuard;

};

#undef UE_API
