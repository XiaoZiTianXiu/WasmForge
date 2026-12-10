// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Linq;
using System.Collections.Generic;

namespace UnrealBuildTool.Rules
{
    public class Chaos_Windows : Chaos
    {
        public Chaos_Windows(ReadOnlyTargetRules Target) : base(Target)
        {
			// Disabling the optimized VectorGather call because it is causing crashes on PC.
			PublicDefinitions.Add("USE_ISPC_OPTIMIZED_VECTORGATHER=0");
			// Disabling the optimized VectorScatter call because it is causing crashes on PC.
			PublicDefinitions.Add("USE_ISPC_OPTIMIZED_VECTORSCATTER=0");
		}
    }
}
