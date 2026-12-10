// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


class FString;

/**
 * Singleton wrapper to manage the Tcls proxy connection
 */
class FTencentDll
{
public:
	FTencentDll();
	virtual ~FTencentDll();
	void* Load(const FString& DllPath, const FString& DllFile);
	void Unload();
	inline bool IsLoaded() const { return DllHandle != nullptr; }
	inline void* GetDllHandle() const { return DllHandle; }

private:
	void* DllHandle;
};

