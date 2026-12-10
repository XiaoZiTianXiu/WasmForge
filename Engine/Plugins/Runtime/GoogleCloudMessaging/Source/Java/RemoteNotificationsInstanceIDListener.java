// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
package com.epicgames.unreal;

import android.content.Intent;
import com.google.android.gms.iid.InstanceID;
import com.google.android.gms.iid.InstanceIDListenerService;

public class RemoteNotificationsInstanceIDListener extends InstanceIDListenerService
{
	@Override
	public void onTokenRefresh()
	{
		Intent intent = new Intent( GameActivity.Get().getApplicationContext(), RemoteNotificationsRegistrationIntentService.class );
		startService( intent );
	}
}
