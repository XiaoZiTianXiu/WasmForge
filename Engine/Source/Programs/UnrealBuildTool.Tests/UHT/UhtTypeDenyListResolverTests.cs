// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using EpicGames.Core;
using EpicGames.UHT.Utils;
using Microsoft.Extensions.Logging;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UnrealBuildBase;
using UnrealBuildTool.Modes;

namespace UnrealBuildTool.Tests;

/// <summary>
/// Tests for UhtTypeDenyListResolver: one test module parsed by a real UHT session together with CoreUObject, one test per
/// registration edge kind. Each test lists one type and checks whether the resolver keeps it.
/// </summary>
[TestClass]
public class UhtTypeDenyListResolverTests
{
	private const string TestModule = "UhtDenyListTest";

	/// <summary>The header of the test module, one type pair per edge kind</summary>
	private const string TestHeader = """
		#pragma once
		#include "CoreMinimal.h"
		#include "UObject/Object.h"
		#include "UObject/Interface.h"
		#include "UhtDenyListTest.generated.h"

		UCLASS() class UDLPropType : public UObject { GENERATED_BODY() };
		UCLASS() class UDLPropOwner : public UObject { GENERATED_BODY() UPROPERTY() TObjectPtr<UDLPropType> Prop; };

		UCLASS() class UDLBase : public UObject { GENERATED_BODY() };
		UCLASS() class UDLChild : public UDLBase { GENERATED_BODY() };

		UINTERFACE() class UDLIface : public UInterface { GENERATED_BODY() };
		class IDLIface { GENERATED_BODY() };
		UCLASS() class UDLImplementer : public UObject, public IDLIface { GENERATED_BODY() };

		UCLASS() class UDLParamType : public UObject { GENERATED_BODY() };
		UCLASS() class UDLFunctionOwner : public UObject { GENERATED_BODY() UFUNCTION() void Take(UDLParamType* Param) {} };

		UCLASS() class UDLWithinOuter : public UObject { GENERATED_BODY() };
		UCLASS(Within = DLWithinOuter) class UDLWithin : public UObject { GENERATED_BODY() };

		UCLASS() class UDLDelegateOwner : public UObject
		{
			GENERATED_BODY()
			DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOwnedEvent);
		};

		USTRUCT() struct FDLInner { GENERATED_BODY() UPROPERTY() int32 Value = 0; };
		USTRUCT() struct FDLOuter { GENERATED_BODY() UPROPERTY() FDLInner Inner; };

		UENUM() enum class EDLEnum : uint8 { A, B };
		USTRUCT() struct FDLEnumUser { GENERATED_BODY() UPROPERTY() EDLEnum Value = EDLEnum::A; };

		UCLASS() class UDLPartialOwner : public UObject { GENERATED_BODY() };
		UCLASS() class UDLPartialPropType : public UObject { GENERATED_BODY() };
		UPARTIAL(UDLPartialOwner) struct FDLPartial { GENERATED_BODY() UPROPERTY() TObjectPtr<UDLPartialPropType> PartialProp; };

		UCLASS() class UDLDelegateParamType : public UObject { GENERATED_BODY() };
		DECLARE_DYNAMIC_DELEGATE_OneParam(FDLPackageDelegate, UDLDelegateParamType*, Param);

		UCLASS() class UDLMetaType : public UObject { GENERATED_BODY() };
		UCLASS() class UDLMetaOwner : public UObject { GENERATED_BODY() UPROPERTY() TSubclassOf<UDLMetaType> MetaProp; };

		UCLASS() class UDLUnreferenced : public UObject { GENERATED_BODY() };
		""";

	private static UhtSession? s_session = null;
	private static DirectoryReference? s_root = null;

	/// <summary>
	/// Parses CoreUObject and the test module once for all tests
	/// </summary>
	/// <param name="context">The test context</param>
	[ClassInitialize]
	public static void ParseHeaders(TestContext context)
	{
		DirectoryReference root = DirectoryReference.Combine(new DirectoryReference(Path.GetTempPath()), $"UhtDenyListTest-{Guid.NewGuid():N}");
		s_root = root;
		DirectoryReference testDir = DirectoryReference.Combine(root, TestModule);
		DirectoryReference.CreateDirectory(DirectoryReference.Combine(testDir, "Public"));
		FileReference header = FileReference.Combine(testDir, "Public", "UhtDenyListTest.h");
		FileReference.WriteAllText(header, TestHeader);

		DirectoryReference coreUObject = DirectoryReference.Combine(Unreal.EngineDirectory, "Source", "Runtime", "CoreUObject");
		UHTManifest manifest = new()
		{
			IsGameTarget = true,
			RootLocalPath = Unreal.RootDirectory.FullName,
			TargetName = "UhtDenyListTest",
			ExternalDependenciesFile = FileReference.Combine(root, "test.deps").FullName,
			Modules = [CreateModule(coreUObject, "CoreUObject", UHTModuleType.EngineRuntime, root), CreateModule(testDir, TestModule, UHTModuleType.GameRuntime, root)],
		};
		manifest.Modules[1].ModuleDependencies.Add("CoreUObject");
		FileReference manifestFile = FileReference.Combine(root, "test.uhtmanifest");
		FileReference.WriteAllText(manifestFile, System.Text.Json.JsonSerializer.Serialize(manifest));

		CaptureLogger logger = new();
		UhtSession session = new(logger)
		{
			Tables = new UhtTables(),
			Config = new UhtConfigImpl(new CommandLineArguments([])),
			FileManager = new UhtStdFileManager(),
			EngineDirectory = Unreal.EngineDirectory.FullName,
			NoOutput = true,
			NoDefaultExporters = true,
			GoWide = false,
		};
		session.Run(manifestFile.FullName);
		Assert.IsFalse(session.HasErrors, $"UHT reported errors while parsing the test headers: {String.Join(" | ", logger.Events.Where(x => x.Level >= LogLevel.Warning).Take(20))}");
		s_session = session;
	}

	/// <summary>
	/// Deletes the test's temporary folder
	/// </summary>
	[ClassCleanup]
	public static void DeleteTempFolder()
	{
		if (s_root != null && DirectoryReference.Exists(s_root))
		{
			try
			{
				DirectoryReference.Delete(s_root, true);
			}
			catch (IOException)
			{
				// A file still open in the temp folder only leaves it behind; the tests have already run
			}
		}
	}

	/// <summary>
	/// A manifest module for every header of a folder that includes its generated header, as UnrealBuildTool lists them
	/// </summary>
	/// <param name="baseDir">The module folder</param>
	/// <param name="name">The module name</param>
	/// <param name="type">The module type</param>
	/// <param name="root">The test's output folder</param>
	/// <returns>The manifest module</returns>
	private static UHTManifest.Module CreateModule(DirectoryReference baseDir, string name, UHTModuleType type, DirectoryReference root)
	{
		List<string> Headers(string sub)
		{
			DirectoryReference dir = DirectoryReference.Combine(baseDir, sub);
			if (!DirectoryReference.Exists(dir))
			{
				return [];
			}
			return [.. DirectoryReference.EnumerateFiles(dir, "*.h", SearchOption.AllDirectories)
				.Where(file => FileReference.ReadAllText(file).Contains(".generated.h\"", StringComparison.Ordinal))
				.Select(file => file.FullName)
				.OrderBy(file => file, StringComparer.Ordinal)];
		}
		DirectoryReference output = DirectoryReference.Combine(root, "Inc", name);
		return new UHTManifest.Module
		{
			Name = name,
			ModuleType = type,
			BaseDirectory = baseDir.FullName,
			IncludePaths = [DirectoryReference.Combine(baseDir, "Public").FullName],
			OutputDirectory = output.FullName,
			PublicHeaders = Headers("Public"),
			InternalHeaders = Headers("Internal"),
			PrivateHeaders = Headers("Private"),
			GeneratedCPPFilenameBase = FileReference.Combine(output, $"{name}.gen").FullName,
			PublicDefines = name == "CoreUObject" ? ["WITH_VERSE_COMPILER=0", "UE_WITH_GC_BARRIER=0"] : [],
			AllowUETypesInNamespaces = true,
			MinimizeGeneratedIncludes = true,
		};
	}

	/// <summary>
	/// Resolves a deny list of one name with no function keep list
	/// </summary>
	/// <param name="name">The listed type</param>
	/// <returns>The resolution</returns>
	private static UhtTypeDenyListResolution Resolve(string name)
	{
		Assert.IsNotNull(s_session);
		return UhtTypeDenyListResolver.Resolve(s_session, new HashSet<string>([name], StringComparer.Ordinal), function => true);
	}

	/// <summary>
	/// Checks that a listed type stays registered, kept by the expected field
	/// </summary>
	/// <param name="name">The listed type</param>
	/// <param name="field">Text the keeping field's description contains</param>
	private static void AssertKept(string name, string field)
	{
		UhtTypeDenyListResolution resolution = Resolve(name);
		Assert.IsFalse(resolution.Denied.Contains(name), $"{name} should stay registered");
		Assert.IsTrue(resolution.Kept.Any(x => x.Type == name && x.Field.Contains(field, StringComparison.Ordinal)), $"{name} should be kept by {field}, got {String.Join(", ", resolution.Kept)}");
	}

	/// <summary>A class named by a registered property is kept</summary>
	[TestMethod]
	public void PropertyTypeIsKept() => AssertKept("UDLPropType", "Prop");

	/// <summary>The super class of a registered class is kept</summary>
	[TestMethod]
	public void SuperClassIsKept() => AssertKept("UDLBase", "UDLChild");

	/// <summary>A native IInterface base keeps its UInterface class</summary>
	[TestMethod]
	public void InterfaceIsKept() => AssertKept("UDLIface", "UDLImplementer");

	/// <summary>A class named by a function parameter is kept</summary>
	[TestMethod]
	public void FunctionParameterTypeIsKept() => AssertKept("UDLParamType", "Param");

	/// <summary>The within class of a registered class is kept</summary>
	[TestMethod]
	public void WithinClassIsKept() => AssertKept("UDLWithinOuter", "UDLWithin");

	/// <summary>A delegate signature declared in a listed class keeps the class (the package registers every signature)</summary>
	[TestMethod]
	public void DelegateOuterIsKept() => AssertKept("UDLDelegateOwner", "FDLOwnedEvent");

	/// <summary>A struct named by a registered struct member is kept</summary>
	[TestMethod]
	public void StructMemberIsKept() => AssertKept("FDLInner", "Inner");

	/// <summary>An enum named by a registered property is kept</summary>
	[TestMethod]
	public void EnumIsKept() => AssertKept("EDLEnum", "Value");

	/// <summary>A partial keeps the class it extends (the partial always registers into it)</summary>
	[TestMethod]
	public void PartialOwnerIsKept() => AssertKept("UDLPartialOwner", "FDLPartial");

	/// <summary>A class named by a partial's property is kept</summary>
	[TestMethod]
	public void PartialPropertyTypeIsKept() => AssertKept("UDLPartialPropType", "PartialProp");

	/// <summary>A class named by a parameter of a package-level delegate signature is kept (the package registers every signature)</summary>
	[TestMethod]
	public void PackageDelegateParameterTypeIsKept() => AssertKept("UDLDelegateParamType", "Param");

	/// <summary>The meta class of a registered TSubclassOf property is kept</summary>
	[TestMethod]
	public void MetaClassIsKept() => AssertKept("UDLMetaType", "MetaProp");

	/// <summary>A listed type that nothing registered references stays denied</summary>
	[TestMethod]
	public void UnreferencedTypeStaysDenied()
	{
		UhtTypeDenyListResolution resolution = Resolve("UDLUnreferenced");
		Assert.IsTrue(resolution.Denied.Contains("UDLUnreferenced"));
		Assert.AreEqual(0, resolution.Kept.Count);
	}
}
