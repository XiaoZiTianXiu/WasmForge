// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API MEDIAPROFILE_API

class UMediaProfile;
class UProxyMediaSource;
class UProxyMediaOutput;

class IMediaProfileManager
{
public:
	static UE_API IMediaProfileManager& Get();

	/** IMediaProfileManager structors */
	virtual ~IMediaProfileManager() {}
	
	/** Get the current profile used by the manager. Can be null. */
	virtual UMediaProfile* GetCurrentMediaProfile() const = 0;
	
	/** Set the current profile used by the manager. */
	virtual void SetCurrentMediaProfile(UMediaProfile* InMediaProfile) = 0;

	/** Get all the media source proxy. */
	virtual TArray<UProxyMediaSource*> GetAllMediaSourceProxy() const = 0;

	/** Get all the media output proxy. */
	virtual TArray<UProxyMediaOutput*> GetAllMediaOutputProxy() const = 0;

	/** Delegate type for media profile changed event */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnMediaProfileChanged, UMediaProfile* /*Preivous*/, UMediaProfile* /*New*/);

	/** Delegate for media profile changed event */
	virtual FOnMediaProfileChanged& OnMediaProfileChanged() = 0;
};

#undef UE_API
