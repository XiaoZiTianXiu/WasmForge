// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Text.Json;
using EpicGames.Core;
using EpicGames.UHT.Serialization;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UnrealBuildTool.Manifests;
using UnrealBuildTool.Tests.TestUtilities;

namespace UnrealBuildTool.Tests;

[TestClass]
public class NativeClassManifestTests
{
	static UhtModuleClasses MakeClasses(params string[] classNames)
	{
		UhtModuleClasses classes = new();
		classes.Classes.AddRange(classNames);
		return classes;
	}

	static FileReference WriteClassesJson(DirectoryReference directory, string moduleName, UhtModuleClasses classes)
	{
		FileReference file = FileReference.Combine(directory, moduleName + UhtModuleClasses.FileExtension);
		DirectoryReference.CreateDirectory(file.Directory);
		FileReference.WriteAllText(file, System.Text.Json.JsonSerializer.Serialize(classes, UhtJsonSerializerContext.Default.UhtModuleClasses));
		return file;
	}

	[TestMethod]
	public void JsonRoundTripPreservesEveryTypeKind()
	{
		using SafeTestDirectory root = TestDirs.Create();

		NativeClassManifest written = new() { BuildId = "build-id" };
		UhtModuleClasses engine = new();
		engine.Classes.AddRange(["Actor", "Pawn"]);
		engine.Structs.Add("Vector");
		engine.Enums.Add("EWorldType");
		engine.Delegates.AddRange(["ActorPerceptionUpdatedDelegate__DelegateSignature", "Actor:ActorBeginOverlapSignature__DelegateSignature"]);
		engine.ScriptNames["SystemLibrary"] = "KismetSystemLibrary";
		engine.ScriptNames["DeprecatedSystemLibrary"] = "KismetSystemLibrary";
		written.Modules.Add("Engine", engine);
		// An authoritative-empty module must survive the round trip as empty, not as absent.
		written.Modules.Add("Silent", new UhtModuleClasses());

		FileReference file = FileReference.Combine(new DirectoryReference(root.TemporaryDirectory), "Test" + NativeClassManifest.FileExtension);
		FileReference.WriteAllText(file, NativeClassManifestJsonSerialization.ToJsonString(written));

		Assert.IsTrue(NativeClassManifestJsonSerialization.TryRead(file, out NativeClassManifest? read, NullLogger.Instance));
		Assert.AreEqual("build-id", read.BuildId);
		Assert.AreEqual(2, read.Modules.Count);
		CollectionAssert.AreEqual(new[] { "Actor", "Pawn" }, read.Modules["Engine"].Classes);
		CollectionAssert.AreEqual(new[] { "Vector" }, read.Modules["Engine"].Structs);
		CollectionAssert.AreEqual(new[] { "EWorldType" }, read.Modules["Engine"].Enums);
		CollectionAssert.AreEqual(new[] { "ActorPerceptionUpdatedDelegate__DelegateSignature", "Actor:ActorBeginOverlapSignature__DelegateSignature" }, read.Modules["Engine"].Delegates);
		CollectionAssert.AreEqual(new Dictionary<string, string> { ["DeprecatedSystemLibrary"] = "KismetSystemLibrary", ["SystemLibrary"] = "KismetSystemLibrary" }, read.Modules["Engine"].ScriptNames);
		Assert.AreEqual(0, read.Modules["Silent"].Classes.Count);
	}

	[TestMethod]
	public void JsonSerializationIsOrderIndependent()
	{
		NativeClassManifest ascending = new() { BuildId = "id" };
		ascending.Modules.Add("Alpha", MakeClasses("A"));
		ascending.Modules.Add("Beta", MakeClasses("B"));

		NativeClassManifest descending = new() { BuildId = "id" };
		descending.Modules.Add("Beta", MakeClasses("B"));
		descending.Modules.Add("Alpha", MakeClasses("A"));

		// Two targets sharing a directory build the same module set in different orders. If the
		// bytes differed, each would rewrite the other's file forever and trip -NoManifestChanges.
		Assert.AreEqual(
			NativeClassManifestJsonSerialization.ToJsonString(ascending),
			NativeClassManifestJsonSerialization.ToJsonString(descending));
	}

	// The manifest beside a monolithic executable is streamed by depth rather than parsed into an object
	// (NativeClassIndex.cpp in UnrealConsoleRuntime): "Modules" directly under the root, one object per module holding
	// the type-name arrays, and ScriptNames as an object of strings. A change to this layout needs a matching change there.
	[TestMethod]
	public void JsonLayoutMatchesTheStreamingReader()
	{
		NativeClassManifest manifest = new();
		UhtModuleClasses engine = MakeClasses("Actor");
		engine.Structs.Add("Vector");
		engine.Enums.Add("EWorldType");
		engine.Delegates.Add("Actor:ActorBeginOverlapSignature__DelegateSignature");
		engine.ScriptNames["SystemLibrary"] = "KismetSystemLibrary";
		manifest.Modules.Add("Engine", engine);

		using JsonDocument document = JsonDocument.Parse(NativeClassManifestJsonSerialization.ToJsonString(manifest));
		JsonElement root = document.RootElement;
		Assert.AreEqual("", root.GetProperty("BuildId").GetString());
		JsonElement module = root.GetProperty("Modules").GetProperty("Engine");
		Assert.AreEqual("Actor", module.GetProperty("Classes")[0].GetString());
		Assert.AreEqual("Vector", module.GetProperty("Structs")[0].GetString());
		Assert.AreEqual("EWorldType", module.GetProperty("Enums")[0].GetString());
		Assert.AreEqual("Actor:ActorBeginOverlapSignature__DelegateSignature", module.GetProperty("Delegates")[0].GetString());
		Assert.AreEqual("KismetSystemLibrary", module.GetProperty("ScriptNames").GetProperty("SystemLibrary").GetString());
	}

	[TestMethod]
	public void TryReadRejectsMalformedJson()
	{
		using SafeTestDirectory root = TestDirs.Create();
		DirectoryReference directory = new(root.TemporaryDirectory);

		FileReference file = FileReference.Combine(directory, "Broken" + NativeClassManifest.FileExtension);
		FileReference.WriteAllText(file, "{ this is not json");
		Assert.IsFalse(NativeClassManifestJsonSerialization.TryRead(file, out NativeClassManifest? read, NullLogger.Instance));
		Assert.IsNull(read);

		Assert.IsFalse(NativeClassManifestJsonSerialization.TryRead(FileReference.Combine(directory, "Absent" + NativeClassManifest.FileExtension), out _, NullLogger.Instance));

		// Valid JSON, but without Modules it must not read as an empty manifest: a merge would
		// then drop every module another target had recorded.
		FileReference noModules = FileReference.Combine(directory, "NoModules" + NativeClassManifest.FileExtension);
		FileReference.WriteAllText(noModules, "{ \"BuildId\": \"id\" }");
		Assert.IsFalse(NativeClassManifestJsonSerialization.TryRead(noModules, out _, NullLogger.Instance), "A manifest with no Modules property must be rejected");
	}

	[TestMethod]
	public void AggregateRecordsNullPathsAsAuthoritativeAndMissingFilesAsUnknown()
	{
		using SafeTestDirectory root = TestDirs.Create();
		DirectoryReference directory = new(root.TemporaryDirectory);

		Dictionary<string, FileReference?> inputs = new()
		{
			["Present"] = WriteClassesJson(directory, "Present", MakeClasses("Thing")),
			// Known at build time to declare nothing.
			["Empty"] = null,
			// UHT never wrote one, so the module has no answer rather than an empty answer.
			["Missing"] = FileReference.Combine(directory, "Missing" + UhtModuleClasses.FileExtension),
		};

		NativeClassManifest manifest = NativeClassManifestJsonSerialization.Aggregate("id", inputs, NullLogger.Instance);

		Assert.AreEqual("id", manifest.BuildId);
		CollectionAssert.AreEqual(new[] { "Thing" }, manifest.Modules["Present"].Classes);
		Assert.IsTrue(manifest.Modules.ContainsKey("Empty"));
		Assert.AreEqual(0, manifest.Modules["Empty"].Classes.Count);
		Assert.IsFalse(manifest.Modules.ContainsKey("Missing"), "A module whose .classes.json is missing must stay unknown, not be reported as empty");
	}

	[TestMethod]
	public void AggregateSkipsModuleWithUnparseableClassesJson()
	{
		using SafeTestDirectory root = TestDirs.Create();

		FileReference brokenJson = FileReference.Combine(new DirectoryReference(root.TemporaryDirectory), "Broken" + UhtModuleClasses.FileExtension);
		FileReference.WriteAllText(brokenJson, "{ not json at all");

		Dictionary<string, FileReference?> inputs = new() { ["Broken"] = brokenJson };
		NativeClassManifest manifest = NativeClassManifestJsonSerialization.Aggregate("id", inputs, NullLogger.Instance);

		Assert.AreEqual(0, manifest.Modules.Count);
	}
}
