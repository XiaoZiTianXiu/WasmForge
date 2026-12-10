// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9: opt-in size options for a target. Nothing here changes a target that does not ask for it.

using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Text.Json;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using UnrealBuildBase;

namespace UnrealBuildTool
{
	public abstract partial class TargetRules
	{
		/// <summary>
		/// UE 5.9: when true, a plugin in <see cref="DisablePlugins"/> stays disabled even when another enabled plugin's
		/// descriptor lists it as a dependency (the default <see cref="ShouldIgnorePluginDependency"/> drops that dependency, and
		/// keeps the run-time plugin manager in step). Without it UBT re-enables such a plugin ("is being enabled but
		/// found in DisablePlugins list") and its modules are built and linked. A module of a dropped plugin that a Build.cs still
		/// links is reported by UBT (the "denied but linked" warning). Default false: 5.8's behaviour.
		/// </summary>
		[CommandLine("-DisabledPluginsOverrideDependencies")]
		public bool bDisabledPluginsOverrideDependencies { get; set; } = false;

		/// <summary>
		/// UE 5.9: objects with static storage duration get no exit-time destructors in this target (Clang's
		/// -fc++-static-destructors=thread-local; thread_local objects keep theirs). Every static object with a non-trivial
		/// destructor otherwise costs a destructor stub and an atexit registration, several tens of thousands in a game (each
		/// static console variable or command among them). Objects that are not static, such as a console command owned by a
		/// class member or a TUniquePtr, are destroyed as before, so they still unregister when their owner goes away. Only for
		/// a monolithic executable, whose code never unloads (not a modular target, nor one compiled as a DLL), and only with a Clang
		/// (clang-cl on Windows) based on LLVM 20.1 or later; on Apple, an Xcode that Apple_SDK.json maps to LLVM 20.1 or later.
		/// UBT refuses it otherwise whenever it builds the target's makefile (not when generating project files).
		/// Default false.
		/// </summary>
		[RequiresUniqueBuildEnvironment]
		[CommandLine("-NoStaticDestructors")]
		public bool bNoStaticDestructors { get; set; } = false;

		/// <summary>
		/// UE 5.9: write what the trim skill's code attribution needs next to the binary: on Windows the linker map
		/// (sets <see cref="bCreateMapFile"/>), on Wasm the wasm-ld map (<c>&lt;Target&gt;.wasm-ld.map</c>) and the symbol map in every
		/// configuration. Inspect with <c>Engine/Extras/AgentTools/Skills/unreal-trim/scripts/trim_code.py</c>. Default false.
		/// </summary>
		[CommandLine("-WriteSizeReport")]
		public bool bWriteSizeReport
		{
			get => bWriteSizeReportPrivate;
			set
			{
				bWriteSizeReportPrivate = value;
				if (value)
				{
					bCreateMapFile = true;
				}
			}
		}
		private bool bWriteSizeReportPrivate;

		/// <summary>
		/// UE 5.9: a text file naming source files that this target compiles favouring size. In the unity file that includes a
		/// listed file, its #include sits between <c>#pragma optimize("s", on)</c> and <c>#pragma optimize("", on)</c>, so code the
		/// target rarely runs (a profile tells) gets smaller while the rest keeps the command line's settings. One source path per
		/// line, relative to the root directory (the one that holds Engine) or to the project directory, or absolute; '#' starts a
		/// comment. The list file itself is absolute or relative to the project directory (the engine directory for a target
		/// without a project), and a change to it makes a new makefile. Only files compiled in unity files change, and only with
		/// the MSVC compiler (the pragma is MSVC's; the unity file guards it, so other compilers ignore the list). Null (the
		/// default): no file changes.
		/// </summary>
		[RequiresUniqueBuildEnvironment]
		public string? UnityOptimizeForSizeListFile { get; set; }

		/// <summary>
		/// UE 5.9: leave the engine's automation-test suite modules that runtime modules pull in for developer builds
		/// (MassEntityTestSuite, and through it AITestSuite) out of this target. Default false: 5.8 builds them into every
		/// non-Shipping game; the trim profiles set it for game targets. Their tests are then not available in the game.
		/// </summary>
		[CommandLine("-ExcludeEngineTestModules")]
		public bool bExcludeEngineTestModules { get; set; } = false;

		/// <summary>
		/// UE 5.9: the ISPC instruction-set targets this target compiles for x64 and Arm64EC on Windows, Linux and Mac, in place
		/// of the default list (avx512skx-i32x8, avx2, avx, sse4). An ISPC object holds one copy of its kernels per target and
		/// picks the widest one the CPU supports at run time, so a shorter list makes a smaller binary, and runs the kernels with
		/// a narrower instruction set on a CPU whose best target was left out. List them from widest to narrowest: the last one is
		/// the baseline, which every CPU the target supports must run (<see cref="ISPCBaselineOnlyFiles"/> and
		/// <see cref="ISPCStubFiles"/> compile for it). Empty (the default): the default list.
		/// </summary>
		[RequiresUniqueBuildEnvironment]
		public List<string> ISPCTargetsX64 { get; } = [];

		/// <summary>
		/// UE 5.9: ISPC files that this target compiles for the baseline instruction-set target only (the last of the target's
		/// list) instead of for every target. An entry is a file name ("Example.ispc") or a file-name prefix that ends in '*'
		/// ("Example*"); names compare without case. A single-target ISPC object exports the same function names as a
		/// multi-target one, so callers are unchanged. UBT compiles each ISPC file into one code section, which the linker keeps
		/// or drops as a whole, so this is how the wider copies of kernels that a target rarely runs leave its binary; those
		/// kernels then run with the baseline instruction set on every CPU. Empty (the default): every ISPC file compiles for
		/// every target.
		/// </summary>
		[RequiresUniqueBuildEnvironment]
		public List<string> ISPCBaselineOnlyFiles { get; } = [];

		/// <summary>
		/// UE 5.9: ISPC files (named as in <see cref="ISPCBaselineOnlyFiles"/>) whose kernels nothing in this target calls. Their
		/// generated header still comes from the real source, so the C++ that includes it compiles unchanged, but their object is
		/// compiled, for the baseline target only, from a stub UBT writes next to it: the functions the file exports, with empty
		/// bodies (a function that returns a value returns zero). The linker cannot drop unreachable ISPC code on its own (see
		/// <see cref="ISPCBaselineOnlyFiles"/>), so this is how it leaves a binary. A stub that runs does nothing, so list only
		/// files whose exports the target never calls (a linker map or a reference graph of the binary shows it). An export the
		/// stub does not provide (a declaration the generator does not recognise) fails the link as an unresolved symbol, so a
		/// missed one cannot ship. Empty (the default): no stubs.
		/// </summary>
		[RequiresUniqueBuildEnvironment]
		public List<string> ISPCStubFiles { get; } = [];

		/// <summary>
		/// UE 5.9: the trim profiles applied to this target by <see cref="ApplyTrimProfile(string)"/>, in order.
		/// </summary>
		public List<string> AppliedTrimProfiles { get; } = [];

		/// <summary>
		/// UE 5.9: a text file of UCLASS, USTRUCT and UENUM source names (AExampleActor, FExampleStruct, EExampleEnum) that UHT
		/// leaves out of compiled-in registration in this target: one name per line, '#' starts a comment. The type's generated
		/// code is still compiled, but nothing registers it, so unless other code names it the linker drops its code and data.
		/// A listed type that registered reflection data still reaches (a property, parameter, delegate, base or Verse interface,
		/// within class, sparse class data or partial owner) stays registered, and UHT logs each one with the field that keeps it.
		/// A denied type has no UClass, UScriptStruct or UEnum at run time. When native code uses a denied class anyway
		/// (StaticClass(), and so Cast, IsA or NewObject), the run logs it and stops with one fatal error naming every such class
		/// at the end of engine initialization (in a commandlet, once its object system is ready), at once when a class is first used after that check, or at once when an object of it is about to be created (a program target only logs a use that creates no object). Denied structs and enums are not detected. So list only types the target never loads, spawns,
		/// finds, casts to or serializes. The file is absolute or relative to the project directory (the engine directory for a target
		/// without a project); UHT runs again when it changes or when the target's set of UObject modules changes. The configurations of a target share
		/// one generated-code folder, so when they build different UObject modules, build each configuration of a deny-list target in
		/// its own call (the resolution of the last UHT run is the one every configuration compiles). Not supported
		/// with <see cref="bEnableConstInitUObject"/>. Null
		/// (the default): every type is registered.
		/// </summary>
		[RequiresUniqueBuildEnvironment]
		public string? UHTTypeDenyListFile { get; set; }

		/// <summary>
		/// UE 5.9: a text file of function names (one per line, '#' starts a comment). When it is set, a native UFUNCTION that is
		/// not an event, RPC, exec, delegate or Verse function and is not named in the file gets no reflection data in this
		/// target: no UFunction, no parameter properties and no entry in its class's native function table, so the linker drops
		/// its exec thunk and construct code. Nothing can then call it through reflection (Blueprint, FindFunction and
		/// ProcessEvent, dynamic delegates, script), so the file must name every function the target or its cooked content calls
		/// that way: names in TEXT literals and GET_FUNCTION_NAME_CHECKED, dynamic delegate bindings, OnRep_ and AnimNotify_
		/// functions, Blueprint-called functions. Located like <see cref="UHTTypeDenyListFile"/>; UHT runs again when it changes.
		/// Not supported with <see cref="bEnableConstInitUObject"/>. Null (the default): every function keeps its reflection data.
		/// </summary>
		[RequiresUniqueBuildEnvironment]
		public string? UHTFunctionKeepListFile { get; set; }

		/// <summary>
		/// Default dependency filter: drops a dependency on a plugin in <see cref="DisablePlugins"/> when
		/// <see cref="bDisabledPluginsOverrideDependencies"/> is set (UE 5.9); otherwise keeps every dependency (5.8).
		/// Targets that override this keep their own rule (call the base to keep this one too).
		/// </summary>
		public virtual bool ShouldIgnorePluginDependency(PluginInfo parentInfo, PluginReferenceDescriptor descriptor)
		{
			if (!bDisabledPluginsOverrideDependencies || descriptor == null)
			{
				return false;
			}
			return DisablePlugins.Contains(descriptor.Name, StringComparer.OrdinalIgnoreCase)
				|| ProjectDisabledPlugins().Contains(descriptor.Name);
		}

		/// <summary>
		/// Plugins the .uproject disables ("Enabled": false), read once
		/// </summary>
		private HashSet<string> ProjectDisabledPlugins()
		{
			if (ProjectDisabledPluginsCache == null)
			{
				ProjectDisabledPluginsCache = new(StringComparer.OrdinalIgnoreCase);
				if (ProjectFile != null && FileReference.Exists(ProjectFile))
				{
					try
					{
						ProjectDescriptor Project = ProjectDescriptor.FromFile(ProjectFile);
						foreach (PluginReferenceDescriptor Reference in Project.Plugins ?? [])
						{
							if (!Reference.bEnabled)
							{
								ProjectDisabledPluginsCache.Add(Reference.Name);
							}
						}
					}
					catch (Exception Ex)
					{
						throw new BuildException(Ex, "bDisabledPluginsOverrideDependencies: cannot read {0}: {1}", ProjectFile, Ex.Message);
					}
				}
			}
			return ProjectDisabledPluginsCache;
		}
		private HashSet<string>? ProjectDisabledPluginsCache;

		/// <summary>
		/// UE 5.9: applies a trim profile (<c>Engine/Config/TrimProfiles/&lt;Name&gt;.json</c>, or a project's
		/// <c>Config/TrimProfiles/&lt;Name&gt;.json</c>, which wins) to this target: plugin defaults, target switches and
		/// definitions for a client-only game. Call it from the Target.cs constructor after setting Type; every value it sets can
		/// be overridden on the next line. A profile names TargetRules members: booleans, strings, enums by name, and string lists
		/// (appended); "Shipping" holds members applied only to Shipping, "Platforms": { "Wasm": { ... } } per platform. An
		/// unknown member name is an error, so a typo never passes silently. Switches that need a unique build environment are
		/// skipped (with a warning) on an installed engine; the plugin lists still apply there, as a monolithic target compiles the
		/// Projects module for itself. A profile cannot set LinkType. The profile file is a makefile dependency of the target.
		/// </summary>
		/// <param name="ProfileName">Profile name, e.g. "WebMinimal" or "DesktopMinimal"</param>
		public void ApplyTrimProfile(string ProfileName)
		{
			FileReference? ProfileFile = null;
			List<FileReference> Candidates = [];
			if (ProjectFile != null)
			{
				Candidates.Add(FileReference.Combine(ProjectFile.Directory, "Config", "TrimProfiles", ProfileName + ".json"));
			}
			Candidates.Add(FileReference.Combine(Unreal.EngineDirectory, "Config", "TrimProfiles", ProfileName + ".json"));
			ProfileFile = Candidates.FirstOrDefault(FileReference.Exists);
			if (ProfileFile == null)
			{
				throw new BuildException("Trim profile '{0}' not found (looked for {1})", ProfileName, String.Join(", ", Candidates.Select(x => x.FullName)));
			}

			// a change to the profile makes a new makefile, as a change to the Target.cs does
			if (!ExternalDependencies.Contains(ProfileFile.FullName))
			{
				ExternalDependencies.Add(ProfileFile.FullName);
			}

			using JsonDocument Document = JsonDocument.Parse(System.IO.File.ReadAllText(ProfileFile.FullName),
				new JsonDocumentOptions { CommentHandling = JsonCommentHandling.Skip, AllowTrailingCommas = true });
			JsonElement Root = Document.RootElement;
			bool bUnique = !bIsEngineInstalled;
			if (bUnique)
			{
				BuildEnvironment = TargetBuildEnvironment.Unique; // the switches differ from the engine's defaults
			}
			// Least specific first: the root, the platform, the root's Shipping block, the platform's Shipping block
			bool bShipping = Configuration == UnrealTargetConfiguration.Shipping;
			JsonElement ThisPlatform = default;
			bool bHasPlatform = Root.TryGetProperty("Platforms", out JsonElement Platforms) && Platforms.TryGetProperty(Platform.ToString(), out ThisPlatform);
			ApplyTrimProfileMembers(Root, ProfileFile, bUnique);
			if (bHasPlatform)
			{
				ApplyTrimProfileMembers(ThisPlatform, ProfileFile, bUnique);
			}
			if (bShipping && Root.TryGetProperty("Shipping", out JsonElement Shipping))
			{
				ApplyTrimProfileMembers(Shipping, ProfileFile, bUnique);
			}
			if (bShipping && bHasPlatform && ThisPlatform.TryGetProperty("Shipping", out JsonElement PlatformShipping))
			{
				ApplyTrimProfileMembers(PlatformShipping, ProfileFile, bUnique);
			}
			AppliedTrimProfiles.Add(ProfileName);
		}

		private void ApplyTrimProfileMembers(JsonElement Object, FileReference ProfileFile, bool bUnique)
		{
			foreach (JsonProperty Entry in Object.EnumerateObject())
			{
				string Name = Entry.Name;
				if (Name == "Shipping" || Name == "Platforms" || Name.StartsWith("//", StringComparison.Ordinal) || Name == "Description")
				{
					continue;
				}
				MemberInfo? Member;
				try
				{
					Member = (MemberInfo?)GetType().GetProperty(Name, BindingFlags.Public | BindingFlags.Instance)
						?? GetType().GetField(Name, BindingFlags.Public | BindingFlags.Instance);
				}
				catch (AmbiguousMatchException)
				{
					// a member re-declared with `new` in a derived class: take the most derived one
					Member = GetType().GetProperties(BindingFlags.Public | BindingFlags.Instance).Where(x => x.Name == Name)
						.OrderByDescending(x => Depth(x.DeclaringType)).FirstOrDefault();
				}
				if (Member == null)
				{
					throw new BuildException("Trim profile {0}: '{1}' is not a TargetRules member", ProfileFile, Name);
				}
				// the link type decides the build environment and the binaries, which is the target's own decision; set it in the Target.cs
				if (Member.Name == nameof(LinkType))
				{
					throw new BuildException("Trim profile {0}: '{1}' cannot be set by a trim profile; set it in the Target.cs", ProfileFile, Name);
				}
				if (!bUnique && Member.GetCustomAttribute<RequiresUniqueBuildEnvironmentAttribute>() != null)
				{
					Logger?.LogWarning("Trim profile {File}: '{Member}' skipped (needs a unique build environment; this engine is installed)", ProfileFile, Name);
					continue;
				}
				try
				{
					ApplyTrimProfileMember(Member, Entry, Name, ProfileFile);
				}
				catch (BuildException)
				{
					throw;
				}
				catch (Exception Ex)
				{
					throw new BuildException(Ex, "Trim profile {0}: '{1}' = {2}: {3}", ProfileFile, Name, Entry.Value.GetRawText(), Ex.Message);
				}
			}
		}

		private static int Depth(Type? T)
		{
			int N = 0;
			for (; T != null; T = T.BaseType)
			{
				N++;
			}
			return N;
		}

		private void ApplyTrimProfileMember(MemberInfo Member, JsonProperty Entry, string Name, FileReference ProfileFile)
		{
			{
				Type MemberType = Member is PropertyInfo Property ? Property.PropertyType : ((FieldInfo)Member).FieldType;
				object? Current = Member is PropertyInfo P ? P.GetValue(this) : ((FieldInfo)Member).GetValue(this);
				if (Entry.Value.ValueKind == JsonValueKind.Array)
				{
					IEnumerable<string> Items = Entry.Value.EnumerateArray().Select(x => x.GetString() ?? "");
					if (Current is IList List && !MemberType.IsArray)
					{
						foreach (string Item in Items)
						{
							if (!List.Contains(Item))
							{
								List.Add(Item);
							}
						}
						return;
					}
					if (MemberType == typeof(string[]))
					{
						SetTrimMember(Member, ((string[]?)Current ?? []).Concat(Items).Distinct().ToArray());
						return;
					}
					throw new BuildException("Trim profile {0}: '{1}' is not a list", ProfileFile, Name);
				}
				Type ValueType = Nullable.GetUnderlyingType(MemberType) ?? MemberType;
				object Value;
				if (ValueType == typeof(bool))
				{
					Value = Entry.Value.GetBoolean();
				}
				else if (ValueType == typeof(int))
				{
					Value = Entry.Value.GetInt32();
				}
				else if (ValueType == typeof(string))
				{
					Value = Entry.Value.GetString() ?? "";
				}
				else if (ValueType.IsEnum)
				{
					Value = Enum.Parse(ValueType, Entry.Value.GetString() ?? "", true);
				}
				else
				{
					throw new BuildException("Trim profile {0}: '{1}' has a type the profile cannot set ({2})", ProfileFile, Name, ValueType.Name);
				}
				SetTrimMember(Member, Value);
			}
		}

		private void SetTrimMember(MemberInfo Member, object Value)
		{
			if (Member is PropertyInfo Property)
			{
				if (!Property.CanWrite)
				{
					throw new BuildException("Trim profile: '{0}' is read-only", Property.Name);
				}
				Property.SetValue(this, Value);
			}
			else
			{
				((FieldInfo)Member).SetValue(this, Value);
			}
		}
	}

	public partial class ReadOnlyTargetRules
	{
#pragma warning disable CS1591
		public bool bDisabledPluginsOverrideDependencies => Inner.bDisabledPluginsOverrideDependencies;
		public bool bNoStaticDestructors => Inner.bNoStaticDestructors;
		public bool bWriteSizeReport => Inner.bWriteSizeReport;
		public string? UnityOptimizeForSizeListFile => Inner.UnityOptimizeForSizeListFile;
		public bool bExcludeEngineTestModules => Inner.bExcludeEngineTestModules;
		public IReadOnlyList<string> ISPCTargetsX64 => Inner.ISPCTargetsX64;
		public IReadOnlyList<string> ISPCBaselineOnlyFiles => Inner.ISPCBaselineOnlyFiles;
		public IReadOnlyList<string> ISPCStubFiles => Inner.ISPCStubFiles;
		public IReadOnlyList<string> AppliedTrimProfiles => Inner.AppliedTrimProfiles;
		public string? UHTTypeDenyListFile => Inner.UHTTypeDenyListFile;
		public string? UHTFunctionKeepListFile => Inner.UHTFunctionKeepListFile;
#pragma warning restore CS1591
	}
}
