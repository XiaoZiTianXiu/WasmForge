// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorldBookmark/IWorldBookmarkModule.h"

class FName;

namespace UE::Doodle
{

/** Id of the doodle column contributed to the World Bookmark browser */
FName GetWorldBookmarkColumnId();

/** Builds the doodle column to hand to IWorldBookmarkModule::RegisterColumn */
UE::WorldBookmark::IWorldBookmarkModule::FColumnEntry MakeWorldBookmarkColumnEntry();

} // UE::Doodle
