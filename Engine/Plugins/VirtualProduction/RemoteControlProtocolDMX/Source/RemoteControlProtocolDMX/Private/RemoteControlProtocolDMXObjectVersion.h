// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once


struct FGuid;

// Custom serialization version for changes to Remote Control Protocol DMX Objects
struct FRemoteControlProtocolDMXObjectVersion
{
	enum Type
	{
		// Roughly corresponds to 4.27
		BeforeCustomVersionWasAdded = 0,

		// Move Remote Control Protocol DMX Entity Properties to the Extra Setting struct so they can be customized
		MoveRemoteControlProtocolDMXEntityPropertiesToExtraSettingStruct,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	const static FGuid GUID;

private:
	FRemoteControlProtocolDMXObjectVersion() {}
};
