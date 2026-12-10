// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Web platform: RAD's kde_profile.cpp is not in the engine's Oodle source zip. The official library is built with
// OODLE_CUSTOM_REDUCED_PROFILE (which keeps its encoder output identical), and with it newlz.cpp references this function, which
// only OodleLZ_Profile_Reduced calls; nothing in UE asks for that profile.
#include "oodlecore.h"
#include "newlz_vtable.h"

OODLE_NS_START
void kraken_custom_reduced_profile(newlz_vtable* pvtable)
{
	(void)pvtable;
}
OODLE_NS_END
