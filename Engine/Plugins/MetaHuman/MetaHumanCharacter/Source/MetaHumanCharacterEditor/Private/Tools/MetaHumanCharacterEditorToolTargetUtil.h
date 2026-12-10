// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UToolTarget;
class UMetaHumanCharacter;

/**
 * Utility and helper functions to interact with tool targets
 * Largely based on ModelingToolTargetUtil.h
 */
namespace UE::ToolTarget
{

/**
 * Returns the MetaHuman Character asset backing a tool target, or nullptr if there is no such asset
 */
UMetaHumanCharacter* GetTargetMetaHumanCharacter(UToolTarget* InTarget);

} // namespace UE::MetaHuman