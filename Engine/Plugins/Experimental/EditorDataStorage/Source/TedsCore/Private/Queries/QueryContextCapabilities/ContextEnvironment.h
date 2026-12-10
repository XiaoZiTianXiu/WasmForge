// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "Elements/Framework/TypedElementQueryFunctions.h"

namespace UE::Editor::DataStorage
{
	class FEnvironment;
} // namespace UE::Editor::DataStorage

namespace UE::Editor::DataStorage::Queries
{
	struct IContextEnvironment : IQueryFunctionResponse
	{
		virtual ~IContextEnvironment() = default;

		virtual FEnvironment* GetEnvironment() = 0;
		virtual const FEnvironment* GetEnvironment() const = 0;
	};
} // namespace UE::Editor::DataStorage::Queries
