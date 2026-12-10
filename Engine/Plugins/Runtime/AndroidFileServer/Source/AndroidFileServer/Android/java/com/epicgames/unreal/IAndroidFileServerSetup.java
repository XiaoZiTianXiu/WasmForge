// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

package com.epicgames.unreal;

public interface IAndroidFileServerSetup
{
	public boolean AndroidFileServer_Init(String filename);
	public boolean AndroidFileServer_Verify(String Token);
}
