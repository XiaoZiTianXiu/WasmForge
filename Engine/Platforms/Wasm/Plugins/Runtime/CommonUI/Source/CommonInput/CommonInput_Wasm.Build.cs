// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// One Wasm platform covers desktops and phones: mouse and keyboard needs an attached mouse there (FWasmApplication::IsMouseAttached:
// a fine pointer or a mouse event seen), so a phone stays on touch and a game's mouse cursor stays hidden
public class CommonInput_Wasm : CommonInput
{
	public CommonInput_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}

	protected override bool bPlatformKBMRequiresAttachedMouse { get { return true; } }
}
