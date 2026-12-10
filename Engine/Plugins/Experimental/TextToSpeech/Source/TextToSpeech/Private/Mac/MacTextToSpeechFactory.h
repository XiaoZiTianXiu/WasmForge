// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
// We're doing this as the TextToSpeechModule.cpp is using COMPILED_PLATFORM_HEADER
// which doesn't have a clean way to override and point to a shared platform.
#include "Apple/AppleTextToSpeechFactory.h"