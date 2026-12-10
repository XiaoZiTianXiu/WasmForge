// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FilterConfigIdentifiers.h"

namespace UE::Sequencer::ConfigIds
{
const TCHAR* LinkedConfigSubId = TEXT(""); // TODO UE-362151: For now empty so we load using the old config entry, see below.

const TCHAR* Sequencer_InstancedConfigSubId = TEXT("Outliner");
const TCHAR* CurveEditor_InstancedConfigId = TEXT("CurveEditor");

const TCHAR* FilterArea_Outliner = TEXT("Outliner");
const TCHAR* FilterArea_CurveEditor = TEXT("CurveEditor");

} // namespace UE::Sequencer