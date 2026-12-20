// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class NNERuntimeRDG_Wasm : NNERuntimeRDG
{
	public NNERuntimeRDG_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		if (Target.Type != TargetType.Editor && Target.Type != TargetType.Program)
		{
			PublicDefinitions.Add("WITH_NNE_RUNTIME_HLSL");
		}
	}
}
