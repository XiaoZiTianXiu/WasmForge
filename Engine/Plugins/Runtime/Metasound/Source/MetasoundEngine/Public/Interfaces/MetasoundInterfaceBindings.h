// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "MetasoundFrontendDocument.h"


namespace Metasound::Engine
{
	METASOUNDENGINE_API void RegisterInterfaceBindings(const TArray<FMetasoundFrontendInterfaceBinding>& InBindings);
	METASOUNDENGINE_API bool UnregisterInterfaceBinding(const FMetasoundFrontendVersion& InInputInterfaceVersion, const FMetasoundFrontendVersion& InOutputInterfaceVersion);
	METASOUNDENGINE_API bool UnregisterAllInterfaceBindings(const FMetasoundFrontendVersion& InInputInterfaceVersion);
} // namespace Metasound::Engine
