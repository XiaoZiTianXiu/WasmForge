// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.DependencyGraphs;

internal class TextDependencyGraphNode(string name) : DependencyGraphNode
{
	public override string Name => name;
}
