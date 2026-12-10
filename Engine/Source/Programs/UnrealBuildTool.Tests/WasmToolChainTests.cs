// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace UnrealBuildTool.Tests;

/// <summary>
/// The web platform's em++ response-file arguments (WasmToolChain). em++ reads its response file with Python's shlex in POSIX
/// mode and cuts a --use-port value at a ':' after its second character, so every argument must come back from both as written.
/// </summary>
[TestClass]
public class WasmToolChainTests
{
	const string WebGpuPort = "Engine/Platforms/Wasm/Build/ThirdParty/emdawnwebgpu/emdawnwebgpu.port.py";

	[TestMethod]
	public void TestQuoteForResponseFile()
	{
		Func<string, string>? quote = GetWasmToolChainMethod<Func<string, string>>("QuoteForResponseFile");
		if (quote == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// An apostrophe or a space is safe inside double quotes; '\' and '"' are escaped (an argument may hold either)
		Assert.AreEqual("\"C:/Team's_UE/Engine/Binaries/Wasm/Game.js\"", quote("C:/Team's_UE/Engine/Binaries/Wasm/Game.js"));
		Assert.AreEqual("\"C:/Program Files/Epic Games/UE_5.9/Engine/Game.js\"", quote("C:/Program Files/Epic Games/UE_5.9/Engine/Game.js"));
		Assert.AreEqual("\"/srv/u/we\\\"ird/back\\\\slash/Game.js\"", quote("/srv/u/we\"ird/back\\slash/Game.js"));
		Assert.AreEqual("\"trailing\\\\\"", quote("trailing\\"));
		Assert.AreEqual("\"\"", quote(""));
	}

	[TestMethod]
	public void TestGetPortFile()
	{
		Func<string, string?>? getPortFile = GetWasmToolChainMethod<Func<string, string?>>("GetPortFile");
		if (getPortFile == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// The port file as em++ names it: up to the first ".py" that ends the value or is followed by ':' and the options
		Assert.AreEqual($"D:/Team's_UE/{WebGpuPort}", getPortFile($"--use-port=D:/Team's_UE/{WebGpuPort}"));
		Assert.AreEqual("/srv/ue/Engine/x.port.py", getPortFile("--use-port=/srv/ue/Engine/x.port.py:file=/srv/ue/data.py"));
		Assert.AreEqual("../Platforms/Wasm/Build/Link/unsigned_heap_offsets.port.py", getPortFile("--use-port=../Platforms/Wasm/Build/Link/unsigned_heap_offsets.port.py"));
		Assert.AreEqual("/srv/ue:5.9/MyGame/Build/game.port.py", getPortFile("--use-port=/srv/ue:5.9/MyGame/Build/game.port.py:opt=1"));
		// Not a port file: built-in ports (a name, with options that may end in .py) and other arguments
		Assert.IsNull(getPortFile("--use-port=sdl2"));
		Assert.IsNull(getPortFile("--use-port=sdl2:option=a.py"));
		Assert.IsNull(getPortFile("-sUSE_ZLIB=1"));
	}

	[TestMethod]
	public void TestGetPortPackageFiles()
	{
		Func<FileReference, ILogger, List<FileReference>>? getPortPackageFiles = GetWasmToolChainMethod<Func<FileReference, ILogger, List<FileReference>>>("GetPortPackageFiles");
		if (getPortPackageFiles == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		DirectoryReference package = DirectoryReference.Combine(new DirectoryReference(Path.GetTempPath()), $"WasmPortPackage-{Guid.NewGuid():N}");
		try
		{
			// A port package as emdawnwebgpu's: the port, its JS libraries and archives; plus what a link must never depend on
			string[] read = ["game.port.py", "src/library_game.js", "wasm64/libgame.a"];
			string[] skipped = ["__pycache__/game.port.cpython-313.pyc", "stray.pyc", ".git/config", "Intermediate/x.o", "Saved/x.log", "Binaries/x.wasm", "DerivedDataCache/x.ddp", ".DS_Store", "src/library_game.js~", "src/.library_game.js.swp", "src/library_game.js.swp", "src/#library_game.js#", "src/library_game.js.orig", "src/library_game.js.rej", "src/save.tmp", "wasm64/obj/game.o"];
			foreach (string file in read.Concat(skipped))
			{
				FileReference reference = FileReference.Combine(package, file);
				DirectoryReference.CreateDirectory(reference.Directory);
				FileReference.WriteAllText(reference, String.Empty);
			}
			FileReference portFile = FileReference.Combine(package, "game.port.py");
			List<FileReference> files = getPortPackageFiles(portFile, NullLogger.Instance);
			Assert.IsTrue(files.Select(x => x.MakeRelativeTo(package).Replace('\\', '/')).SequenceEqual(read.Order(StringComparer.Ordinal)), String.Join(", ", files));

			// A missing port adds nothing (em++ reports it); a folder with too many files adds only the port file
			Assert.AreEqual(0, getPortPackageFiles(FileReference.Combine(package, "missing.port.py"), NullLogger.Instance).Count);
			for (int index = 0; index < 501; index++)
			{
				FileReference.WriteAllText(FileReference.Combine(package, "src", $"generated{index}.js"), String.Empty);
			}
			Assert.IsTrue(getPortPackageFiles(portFile, NullLogger.Instance).SequenceEqual([portFile]));
		}
		finally
		{
			DirectoryReference.Delete(package, true);
		}
	}

	[TestMethod]
	public void TestPortPackageFingerprint()
	{
		Func<DirectoryReference, IEnumerable<FileReference>, string>? fingerprint = GetWasmToolChainMethod<Func<DirectoryReference, IEnumerable<FileReference>, string>>("GetPortPackageFingerprint");
		if (fingerprint == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// The same package under two workspace roots, listed in two orders, gives one fingerprint; a file more or less changes it
		string[] package = ["emdawnwebgpu.port.py", "webgpu/src/library_webgpu.js", "wasm64/libemdawnwebgpu.a"];
		DirectoryReference rootA = new(Path.Combine(Path.GetTempPath(), "WorkspaceA", "Engine", "Platforms", "Wasm", "Build", "ThirdParty", "emdawnwebgpu"));
		DirectoryReference rootB = new(Path.Combine(Path.GetTempPath(), "Team's_UE", "Engine", "Platforms", "Wasm", "Build", "ThirdParty", "emdawnwebgpu"));
		string fromA = fingerprint(rootA, package.Select(x => FileReference.Combine(rootA, x)));
		string fromB = fingerprint(rootB, package.Reverse().Select(x => FileReference.Combine(rootB, x)));
		Assert.AreEqual(fromA, fromB);
		Assert.AreNotEqual(fromA, fingerprint(rootA, package.Skip(1).Select(x => FileReference.Combine(rootA, x))));
		Assert.AreNotEqual(fromA, fingerprint(rootA, package.Append("wasm32/libemdawnwebgpu.a").Select(x => FileReference.Combine(rootA, x))));
	}

	[TestMethod]
	public void TestToolPathForHost()
	{
		Func<string, char, string>? toToolPath = GetWasmToolChainMethod<Func<string, char, string>>("ToToolPathForSeparator");
		Func<string, string>? quote = GetWasmToolChainMethod<Func<string, string>>("QuoteForResponseFile");
		if (toToolPath == null || quote == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// Windows: '\' is the separator and becomes '/', so a quoted path holds nothing llvm-ar's Windows tokenizer would read differently
		Assert.AreEqual("C:/Team's_UE/Engine/Intermediate/Core.o", toToolPath("C:\\Team's_UE\\Engine\\Intermediate\\Core.o", '\\'));
		Assert.AreEqual("\"C:/Team's_UE/Engine/Intermediate/Core.o\"", quote(toToolPath("C:\\Team's_UE\\Engine\\Intermediate\\Core.o", '\\')));
		// Linux and Mac: '\' is a character of a folder name and stays; the quoted form escapes it for the GNU tokenizer
		Assert.AreEqual("/srv/ue\\5.9/Engine/Intermediate/Core.o", toToolPath("/srv/ue\\5.9/Engine/Intermediate/Core.o", '/'));
		Assert.AreEqual("\"/srv/ue\\\\5.9/Engine/Intermediate/Core.o\"", quote(toToolPath("/srv/ue\\5.9/Engine/Intermediate/Core.o", '/')));
		// The two -ffile-prefix-map forms of a root are one on Linux and Mac (the toolchain drops the duplicate)
		Assert.AreEqual("/srv/ue/Engine", toToolPath("/srv/ue/Engine", '/'));
	}

	[TestMethod]
	public void TestQuoteCompileArgument()
	{
		Func<string, string>? quote = GetWasmToolChainMethod<Func<string, string>>("Quote");
		if (quote == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// clang's GNU response-file tokenizer reads '\' and an apostrophe as escapes and quotes: both prefix-map forms of an
		// engine root with an apostrophe are quoted and escaped, a plain flag is unchanged
		Assert.AreEqual("\"-ffile-prefix-map=C:\\\\Team's_UE\\\\Engine=/Engine\"", quote("-ffile-prefix-map=C:\\Team's_UE\\Engine=/Engine"));
		Assert.AreEqual("\"-ffile-prefix-map=C:/Team's_UE/Engine=/Engine\"", quote("-ffile-prefix-map=C:/Team's_UE/Engine=/Engine"));
		Assert.AreEqual("-ffile-prefix-map=C:/UE/Engine=/Engine", quote("-ffile-prefix-map=C:/UE/Engine=/Engine"));
	}

	[TestMethod]
	public void TestQuotePassThrough()
	{
		Func<string, string>? quotePassThrough = GetWasmToolChainMethod<Func<string, string>>("QuotePassThrough");
		if (quotePassThrough == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// Every entry is one literal argument: its value is always quoted, and em++'s split returns exactly what the module wrote
		(string Argument, string Expected)[] cases =
		[
			($"--use-port=D:/Team's_UE/{WebGpuPort}", $"--use-port=\"D:/Team's_UE/{WebGpuPort}\""),
			($"--use-port=C:/Program Files/UE/{WebGpuPort}", $"--use-port=\"C:/Program Files/UE/{WebGpuPort}\""),
			("--use-port=../Platforms/Wasm/Build/ThirdParty/emdawnwebgpu/emdawnwebgpu.port.py", "--use-port=\"../Platforms/Wasm/Build/ThirdParty/emdawnwebgpu/emdawnwebgpu.port.py\""),
			("--use-port=sdl2", "--use-port=\"sdl2\""),
			("--js-library=C:\\Game\\Web\\lib.js", "--js-library=\"C:\\\\Game\\\\Web\\\\lib.js\""),
			("--preload-file=/srv/u/we\"ird/data@/data", "--preload-file=\"/srv/u/we\\\"ird/data@/data\""),
			("-sEXPORTED_FUNCTIONS=['_main','_foo']", "-sEXPORTED_FUNCTIONS=\"['_main','_foo']\""),
			("-sDISABLE_EXCEPTION_CATCHING=0", "-sDISABLE_EXCEPTION_CATCHING=\"0\""),
			// Quote characters a module writes are characters of the argument, not shell quoting (emscripten strips a string
			// setting's own quotes, so this export name is still createGame)
			("-sEXPORT_NAME=\"createGame\"", "-sEXPORT_NAME=\"\\\"createGame\\\"\""),
			// An entry without '=', or whose text before the '=' needs quoting, is quoted whole
			("--no-entry", "\"--no-entry\""),
			("-s FOO=1", "\"-s FOO=1\""),
		];
		foreach ((string argument, string expected) in cases)
		{
			Assert.AreEqual(expected, quotePassThrough(argument), argument);
		}
	}

	[TestMethod]
	public void TestGetLoadablePortArgument()
	{
		Func<string, DirectoryReference, string>? getLoadablePortArgument = GetWasmToolChainMethod<Func<string, DirectoryReference, string>>("GetLoadablePortArgument");
		if (getLoadablePortArgument == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// An engine or a project under a folder with ':' (Linux or Mac): relative to the link's working directory, Engine/Source
		Assert.AreEqual("--use-port=../Platforms/Wasm/Build/ThirdParty/emdawnwebgpu/emdawnwebgpu.port.py", getLoadablePortArgument($"--use-port=/srv/ue:5.9/{WebGpuPort}", new DirectoryReference("/srv/ue:5.9/Engine/Source")));
		Assert.AreEqual("--use-port=../../MyGame/Build/game.port.py", getLoadablePortArgument("--use-port=/srv/ue:5.9/MyGame/Build/game.port.py", new DirectoryReference("/srv/ue:5.9/Engine/Source")));
		// The port's options follow the relative path unchanged
		Assert.AreEqual("--use-port=../../MyGame/Build/game.port.py:opt=1", getLoadablePortArgument("--use-port=/srv/ue:5.9/MyGame/Build/game.port.py:opt=1", new DirectoryReference("/srv/ue:5.9/Engine/Source")));

		// A port whose relative path has a ':' too cannot be loaded: a build error that names it
		BuildException ex = Assert.ThrowsExactly<BuildException>(() => getLoadablePortArgument("--use-port=/opt/ports:1/game.port.py", new DirectoryReference("/srv/ue/Engine/Source")));
		StringAssert.Contains(ex.Message, "/opt/ports:1/game.port.py", StringComparison.Ordinal);
		// The same for a port the module passed relative to the working directory
		Assert.ThrowsExactly<BuildException>(() => getLoadablePortArgument("--use-port=../../Proj:1/Build/game.port.py", new DirectoryReference("/srv/ue/Engine/Source")));

		// Unchanged: port files em++ reads whole (a Windows drive, no ':'; with options too, even an option value ending in .py), built-in ports, other arguments
		string[] unchanged =
		[
			$"--use-port=D:/Team's_UE/{WebGpuPort}",
			$"--use-port=/srv/ue/{WebGpuPort}",
			"--use-port=sdl2",
			"--use-port=sdl2_image:formats=png",
			"--use-port=sdl2:option=a.py",
			"--use-port=/srv/ue/Engine/x.port.py:option=1",
			"--use-port=/srv/ue/Engine/x.port.py:file=/srv/ue:5.9/data.py",
			"-sDISABLE_EXCEPTION_CATCHING=0",
			"-sFOO=a:b:c",
		];
		foreach (string argument in unchanged)
		{
			Assert.AreEqual(argument, getLoadablePortArgument(argument, new DirectoryReference("/srv/ue:5.9/Engine/Source")), argument);
		}
	}

	/// <summary>
	/// A static method of the web platform's toolchain, found by name so this project builds without the Wasm platform extension
	/// </summary>
	/// <typeparam name="TDelegate">The method's signature</typeparam>
	/// <param name="name">Name of the method, such as "QuotePassThrough"</param>
	/// <returns>The method, or null when this UnrealBuildTool has no Wasm platform extension</returns>
	static TDelegate? GetWasmToolChainMethod<TDelegate>(string name) where TDelegate : Delegate
	{
		if (typeof(TargetRules).Assembly.GetType("UnrealBuildTool.WasmToolChain") is not Type wasmToolChainType)
		{
			return null;
		}
		MethodInfo method = wasmToolChainType.GetMethod(name, BindingFlags.NonPublic | BindingFlags.Static) ?? throw new InvalidOperationException($"WasmToolChain has no static method {name}");
		return method.CreateDelegate<TDelegate>();
	}
}
