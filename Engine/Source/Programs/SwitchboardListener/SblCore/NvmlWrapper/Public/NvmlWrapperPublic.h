// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if defined(_MSC_VER)
	#define EXPORTLIB __declspec(dllexport)
	#define IMPORTLIB __declspec(dllimport)
#elif defined(__GNUC__)
	#define EXPORTLIB __attribute__((visibility("default")))
	#define IMPORTLIB
#else
	#define EXPORTLIB
	#define IMPORTLIB
#endif
