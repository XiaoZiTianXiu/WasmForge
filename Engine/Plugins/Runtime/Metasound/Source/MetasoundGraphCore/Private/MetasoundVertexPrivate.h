// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace Metasound::VertexPrivate
{
	// Used to control API access when a method must be public but we do not want
	// it to be used outside of this module. 
	struct FPrivateAccessTag
	{
	};
}
