// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Profile/IMediaProfileManager.h"
#include "UObject/GCObject.h"

class UMediaProfile;
class UProxyMediaSource;
class UProxyMediaOutput;

class FMediaProfileManager : public IMediaProfileManager, public FGCObject
{
public:
	FMediaProfileManager();
	virtual ~FMediaProfileManager();

	//~ Begin IMediaProfileManager Interface
	virtual UMediaProfile* GetCurrentMediaProfile() const override;
	virtual void SetCurrentMediaProfile(UMediaProfile* InMediaProfile) override;
	TArray<UProxyMediaSource*> GetAllMediaSourceProxy() const override;
	TArray<UProxyMediaOutput*> GetAllMediaOutputProxy() const override;
	virtual FOnMediaProfileChanged& OnMediaProfileChanged() override;
	//~ End IMediaProfileManager Interface

	//~ Begin FGCObject Interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override
	{
		return TEXT("FMediaProfileManager");
	}
	//~End FGCObject Interface

private:
#if WITH_EDITOR
	void OnMediaProxiesChanged();
#endif

	TArray<TObjectPtr<UProxyMediaSource>> MediaSourceProxies;
	TArray<TObjectPtr<UProxyMediaOutput>> MediaOutputProxies;
	TObjectPtr<UMediaProfile> CurrentMediaProfile;
	FOnMediaProfileChanged MediaProfileChangedDelegate;
};
