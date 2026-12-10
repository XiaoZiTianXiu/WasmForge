// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Dataflow/DataflowTaskGraph.h"

namespace UE::Dataflow
{
	struct FSystem
	{
	public:
		static Dataflow::FSystem& Get();

		/* TaskGraph to schedule Dtaaflow specific tasks */
		Dataflow::FTaskGraph TaskGraph;
	};

}