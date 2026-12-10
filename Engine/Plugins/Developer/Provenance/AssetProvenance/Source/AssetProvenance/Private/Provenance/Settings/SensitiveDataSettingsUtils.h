// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/** Reads what the project settings say about sensitive provenance data. */
namespace UE::AssetProvenance::SensitiveDataSettingsUtils
{
/** @return Whether the project settings ask signing to leave out sensitive data that has nowhere to be stored. */
bool ShouldDropUnstorableSensitiveData();
}
