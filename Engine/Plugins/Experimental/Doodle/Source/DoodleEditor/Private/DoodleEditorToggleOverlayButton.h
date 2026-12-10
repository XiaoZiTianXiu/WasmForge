// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

struct FToolMenuSection;

namespace UE::Doodle
{

struct FToggleOverlayButtonArgs;

/** Adds the button that toggles a doodle overlay to a toolbar section. It is the same button MakeToggleOverlayButton makes. */
void AddToggleOverlayButton(FToolMenuSection& InSection, const FToggleOverlayButtonArgs& InArgs);

} // UE::Doodle
