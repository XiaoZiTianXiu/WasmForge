// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineSubsystemTypes.h"

#import <Foundation/Foundation.h> 

/**
 * Delegate fires when a query for the app bundle id metadata completes
 *
 * @param ResponseDict dictionary containing the metadata response
 */
DECLARE_DELEGATE_OneParam(FOnQueryAppBundleIdResponse, NSDictionary* /*ResponseDict*/);

/** 
 * Helper class for querying app store metadata
 */
@interface FAppStoreUtils : NSObject
{
};


/** Retrieve app store json data */
-(void)queryAppBundleId: (FOnQueryAppBundleIdResponse) completionDelegate;

@end
