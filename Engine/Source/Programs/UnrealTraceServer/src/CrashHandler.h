// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Foundation.h"

// Call once at startup after the log directory is known.
// Installs platform crash handlers and pre-computes the crash report path.
void InstallCrashHandler(const FPath& LogDir);

/* vim: set noexpandtab : */
