// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once
 
// Module includes
#include "OnlineAccountFacebookCommon.h"

@class FBSDKProfile;

/**
 * IOS specialization to support limited login
 */
class FUserOnlineAccountFacebookIOS : public FUserOnlineAccountFacebookCommon
{

public:
	using FUserOnlineAccountFacebookCommon::FUserOnlineAccountFacebookCommon;

	// FOnlineAccountFacebookIOS
	/**
	 * Create from FBSDKProfile when using limited login
	 */
	FUserOnlineAccountFacebookIOS(FBSDKProfile* FromProfile);
	
	/**
	 * Default destructor
	 */
	virtual ~FUserOnlineAccountFacebookIOS();

};
