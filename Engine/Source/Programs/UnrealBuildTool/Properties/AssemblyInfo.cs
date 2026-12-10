// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Reflection;
using System.Runtime.CompilerServices;

// General Information about an assembly is controlled through the following 
// set of attributes. Change these attribute values to modify the information
// associated with an assembly.
[assembly: AssemblyTitle("UnrealBuildTool")]
[assembly: AssemblyDescription("A tool to build Unreal Engine")]
[assembly: AssemblyConfiguration("")]

[assembly: InternalsVisibleTo("UnrealBuildTool.Tests")]

// We are not CLS compliant, as we make extensive use of e.g. uint.
[assembly: CLSCompliant(false)]
