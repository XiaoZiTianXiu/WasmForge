// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using UnrealBuildTool.Configuration.CompileWarnings;

namespace UnrealBuildTool
{
	/// <summary>
	/// Container class used for C++ compiler warning settings.
	/// </summary>
	public partial class CppCompileWarnings
	{
		/*
		 * To add a new compiler warning, you need to do the following:
		 * 1. Copy the following stub code:
		 *		public WarningLevel NEW_WARNING_LEVEL_NAME
		 *		{
		 *			get => ResolveWarning(ParentCppCompileWarnings?.NEW_WARNING_LEVEL_NAME, _NEW_WARNING_LEVEL_NAME);
		 *			set => _NEW_WARNING_LEVEL_NAME = value;
		 *		}
		 *		private WarningLevel _NEW_WARNING_LEVEL_NAME;
		 * 2. Update the ReadOnlyCppCompileWarnings class to include a forwarding property:
		 *		public WarningLevel NEW_WARNING_LEVEL_NAME => _inner.NEW_WARNING_LEVEL_NAME;
		 * 3. Set your default WarningLevel by using WarningLevelDefault attribute (if WarningLevelDefault is not applied to the warning,it will be Default)
		 *		For Target defaults - specify it's initialization context to Target 
		 *		For regular constructor - specify it's initialization context to Constructor
		 *		For both contexts - specify it's initialization context to Any
		 * 4. Access the new property through the (TargetRules|ModuleRules|CppCompileEnvironment).CppCompileWarnings as needed
		 * 5. (Optional) For compiler line support, utilize the ApplyWarningsAttribute system to participate in invocations to GenerateWarningCommandLineAgs.
		 * 6. (Optional) For the ApplyWarningsAttribute, pass in the ArgPosition if the argument must be placed after another set.
		 * 
		 * Note: https://github.com/llvm-mirror/clang/tree/master/test/SemaCXX contains practical examples for various clang warnings.
		 */

		#region -- Constructors --

		/// <summary>
		/// CppCompilerWarnings constructor based off of <see cref="TargetRules"/> context.
		/// </summary>
		/// <param name="targetRulesContextObject">The <see cref="TargetRules"/> context to construct the warnings object from.</param>
		/// <param name="logger">Logger for output.</param>
		/// <remarks>The <see cref="TargetRules"/> implicitly has no default parent context.</remarks>
		public CppCompileWarnings(TargetRules targetRulesContextObject, ILogger? logger)
		{
			BuildContextProvider = new BuildSystemContext(new TargetRulesBuildSettingsProvider(targetRulesContextObject), targetRulesContextObject, null);
			ParentCppCompileWarnings = null;
			_logger = logger;
		}

		/// <summary>
		/// CppCompilerWarnings constructor based off of <see cref="ModuleRules"/> context.
		/// </summary>
		/// <param name="moduleRulesContextObject">The <see cref="ModuleRules"/> context to construct the warnings object from.</param>
		/// <param name="logger">Logger for output.</param>
		/// <remarks>The provided module implicitly has a child relationship to it's <see cref="ModuleRules.Target"/>, and will yield to it's warning specifications unless overridden.</remarks>
		public CppCompileWarnings(ModuleRules moduleRulesContextObject, ILogger? logger)
		{
			BuildContextProvider = new BuildSystemContext(new ModuleRulesBuildSettingsProvider(moduleRulesContextObject), null, moduleRulesContextObject);
			ParentCppCompileWarnings = moduleRulesContextObject.Target.CppCompileWarningSettings;
			_logger = logger;
		}

		/// <summary>
		/// CppCompilerWarnings constructor based off of the explicit relationship between the newly constructed <see cref="CppCompileWarnings"/> object, and the provided parent <see cref="IBuildContextProvider"/> object.
		/// </summary>
		/// <param name="contextObject">The parent context which will be used as the default.</param>
		/// <param name="logger">Logger for output.</param>
		/// <param name="parentCompilerWarnings">The parent compiler warnings to associated with this new compiler warnings instance.</param>
		public CppCompileWarnings(IBuildContextProvider contextObject, ILogger? logger, ReadOnlyCppCompileWarnings? parentCompilerWarnings = null)
		{
			BuildContextProvider = new BuildSystemContext(contextObject);
			ParentCppCompileWarnings = parentCompilerWarnings;
			_logger = logger;
		}

		/// <summary>
		/// Default constructor that uses the <see cref="DefaultBuildContextProvider"/>, and uses <see cref="CppCompileEnvironment"/> default settings 
		/// </summary>
		public CppCompileWarnings()
		{
			BuildContextProvider = new BuildSystemContext(new DefaultBuildContextProvider());
			ApplyDefaults();
		}

		/// <summary>
		/// Creates a memberwise shallow-copy of the provided object.
		/// </summary>
		/// <param name="other">The instance to clone.</param>
		/// <returns>A clone of the provided <see cref="CppCompileWarnings"/>.</returns>
		internal static CppCompileWarnings CreateShallowCopy(CppCompileWarnings other)
		{
			return (CppCompileWarnings)other.MemberwiseClone();
		}

		#endregion -- Constructors --

		#region -- Public API --

		/// <summary>
		/// Adds the provided <see cref="CppCompileWarnings"/> as a direct ancestor, promoting previous parent if it exists.
		/// </summary>
		/// <param name="newParentCppCompilerWarnings">The new direct parent.</param>
		public void AddParent(CppCompileWarnings newParentCppCompilerWarnings)
		{
			if (ParentCppCompileWarnings == null)
			{
				ParentCppCompileWarnings = new ReadOnlyCppCompileWarnings(newParentCppCompilerWarnings);
				return;
			}

			_logger?.LogTrace("Promoting existing parent CppCompileWarnings, and inserting new immediate parent.");
			newParentCppCompilerWarnings.ParentCppCompileWarnings = ParentCppCompileWarnings;

			ParentCppCompileWarnings = new ReadOnlyCppCompileWarnings(newParentCppCompilerWarnings);
		}

		/// <summary>
		/// Removes the immediate parent <see cref="CppCompileWarnings"/>, using the next ancestor.
		/// </summary>
		public void RemoveParent()
		{
			if (ParentCppCompileWarnings == null)
			{
				return;
			}

			_logger?.LogTrace("Removing parent CppCompileWarnings.");
			ReadOnlyCppCompileWarnings? ancestor = ParentCppCompileWarnings.ParentCppCompileWarnings;
			ParentCppCompileWarnings = ancestor;
		}

		#endregion -- Public API --

		private static readonly Lazy<List<(MemberInfo, List<ApplyWarningsAttribute>)>> s_membersWithApplyWarningsAttribute = new(() => GetMembersWithAttributes<ApplyWarningsAttribute>(typeof(CppCompileWarnings), typeof(WarningLevel)));
		private static readonly Lazy<List<(MemberInfo, List<WarningLevelDefaultAttribute>)>> s_membersWithWarningLevelDefaultAttribute = new(() => GetMembersWithAttributes<WarningLevelDefaultAttribute>(typeof(CppCompileWarnings), typeof(WarningLevel)).ToList());
		private static readonly ConcurrentDictionary<MemberInfo, Lazy<Dictionary<Type, List<WarningLevelDefaultAttribute>>>>[] s_groupedAttributes = { [], [], [] };

		/// <summary>
		/// Generates the compiler warnings command line arguments for the requested <see cref="UEToolChain"/> type, and version.
		/// </summary>
		/// <param name="compileEnvironment">The compile environment of the invoking tool chain.</param>
		/// <param name="toolChainType">The type of the invoking toolchain.</param>
		/// <param name="toolChainVersion">The version of the tool chain, if applicable.</param>
		/// <param name="analyzer">The analyzer to use when considering arguments, if applicable.</param>
		/// <returns>A list of the compiler command line arguments for compile warnings.</returns>
		/// <remarks>The type of the tool chain must be the specific class within the hierarchy due to how <see cref="ClangToolChain.GetCompileArguments_WarningsAndErrors"/> applies arguments.</remarks>
		internal IEnumerable<string> GenerateWarningCommandLineArgs(CppCompileEnvironment compileEnvironment, System.Type toolChainType, VersionNumber? toolChainVersion = null, StaticAnalyzer analyzer = StaticAnalyzer.None)
		{
			if (!typeof(UEToolChain).IsAssignableFrom(toolChainType))
			{
				_logger?.LogWarning("Requested command line arguments of a toolchain type ({TypeName}) that is not a part of the UEToolChain hierarchy.", toolChainType.Name);

				return [];
			}

			CompilerWarningsToolChainContext toolChainContext = new CompilerWarningsToolChainContext(compileEnvironment, BuildContextProvider, toolChainType, toolChainVersion, analyzer); //pull out into request?
			List<string> warningArguments = [];
			List<(ApplyWarningsAttribute Attribute, WarningLevel Level, string Name)> warningAttributesBuffer = [];

			foreach ((MemberInfo mi, List<ApplyWarningsAttribute> miAttr) in s_membersWithApplyWarningsAttribute.Value)
			{
				ApplyWarningsAttribute? applyWarningsAttribute = null;

				bool isFirst = true;

				// We only want to iterate this enumerator once since it does quite a lot of work. Also, this is called a lot so avoid Linq
				foreach (ApplyWarningsAttribute? attr in miAttr)
				{
					if (!attr.CanApplyToContext(toolChainContext))
					{
						continue;
					}

					if (isFirst)
					{
						applyWarningsAttribute = attr;
						isFirst = false;
					}
					else
					{
						applyWarningsAttribute = null;
						_logger?.LogWarning("Ambiguous ApplyWarningsAttributes on the property ({PropertyName}), for the provided tool-chain ({ToolChainName}). Skipping this property.", mi.Name, toolChainContext._toolChainType.Name);
						break;
					}
				}

				if (applyWarningsAttribute != null)
				{
					WarningLevel instanceWarningLevel = GetCurrentWarningLevel(mi, this);
					warningAttributesBuffer.Add((applyWarningsAttribute, instanceWarningLevel, mi.Name));
				}
			}

			// Order by ArgPosition, then by member name. Member names are unique, so this is a total order,
			// making the emitted argument sequence deterministic and independent of reflection/source-file layout.
			foreach ((ApplyWarningsAttribute attribute, WarningLevel level, string _) in
				warningAttributesBuffer.OrderBy(static x => x.Attribute.Position).ThenBy(static x => x.Name, StringComparer.Ordinal))
			{
				attribute.ApplyWarningsToArguments(level, toolChainContext, warningArguments);
			}

			return warningArguments;
		}

		#region -- Internal API --

		/// <summary>
		/// Applies the Target context defaults to the provided <see cref="CppCompileWarnings"/>.
		/// </summary>
		/// <param name="cppCompileWarnings">The CppCompileWarnings object to apply target defaults to.</param>
		/// <param name="overwriteSourceValue">Whether to overwrite warning setting values, or set if default.</param>
		/// <remarks>
		/// To have items automatically participate in default setting, use <see cref="BasicWarningLevelDefaultAttribute"/>, with <see cref="InitializationContext.Any"/> or <see cref="InitializationContext.Target"/>.
		/// </remarks>
		internal static void ApplyTargetDefaults(CppCompileWarnings cppCompileWarnings, bool overwriteSourceValue = false)
		{
			cppCompileWarnings._logger?.LogTrace("Applying default C++ Compiler warnings for the Target({TargetName}) context.", cppCompileWarnings.BuildContextProvider?._targetRulesPrivate?.Name);

			foreach ((MemberInfo mi, List<WarningLevelDefaultAttribute> miAttr) in s_membersWithWarningLevelDefaultAttribute.Value)
			{
				WarningLevel defaultWarningLevel = WarningLevel.Default;
				defaultWarningLevel = CoalesceDefaultWarningFromMemberInfo(mi, miAttr, InitializationContext.Target, defaultWarningLevel, cppCompileWarnings.BuildContextProvider, cppCompileWarnings._logger);

				// Obtain instance value, and see if we need to preserve the TargetRules' constructor setting, or apply the default.
				WarningLevel currentWarningLevel = GetCurrentWarningLevel(mi, cppCompileWarnings);

				currentWarningLevel = WarningLevelExtensions.GetAppliedWarningLevel(currentWarningLevel, defaultWarningLevel, overwriteSourceValue);

				SetWarningLevel(mi, cppCompileWarnings, currentWarningLevel);
			}
		}

		internal static WarningLevel CoalesceDefaultWarningFromMemberInfo(MemberInfo mi, List<WarningLevelDefaultAttribute> miAttr, InitializationContext defaultWarningContext, WarningLevel defaultWarningLevel, BuildSystemContext? buildSystemContext, ILogger? logger)
		{
			// This is really slow so needs to be cached.
			Dictionary<Type, List<WarningLevelDefaultAttribute>> groupedAttributes = s_groupedAttributes[(int)defaultWarningContext].GetOrAdd(mi, new Lazy<Dictionary<Type, List<WarningLevelDefaultAttribute>>>(() =>
			{
				IList<WarningLevelDefaultAttribute> attributes = [.. miAttr.Where(prop => prop.Context == InitializationContext.Any || prop.Context == defaultWarningContext)];
				Type fallbackType = typeof(BasicWarningLevelDefaultAttribute);
				return attributes
					.GroupBy(attr => attr.GetType())
					.OrderBy(g => g.Key == fallbackType ? 1 : 0)
					.ToDictionary(g => g.Key, g => g.ToList());
			})).Value;

			IReadOnlyDictionary<string, IWarningLevelResolver> resolvers = WarningLevelResolverRegistry.Resolvers;

			foreach (KeyValuePair<Type, List<WarningLevelDefaultAttribute>> item in groupedAttributes)
			{
				if (resolvers.ContainsKey(item.Key.Name))
				{
					WarningLevel resolvedWarning = resolvers[item.Key.Name].ResolveWarningLevelDefault(item.Value, buildSystemContext);

					defaultWarningLevel = resolvedWarning;
				}
				else if (item.Value.Count == 1)
				{
					logger?.LogInformation("Was unable to find a {Resolver} for the attribute type: {AttributeTypeName}. Falling back to basic retrieval as there's only one attribute.", nameof(IWarningLevelResolver), item.Key.Name);

					WarningLevel resolvedWarning = item.Value[0].GetDefaultLevel(buildSystemContext);

					defaultWarningLevel = resolvedWarning;
				}
				else
				{
					logger?.LogError("Was unable to find a {Resolver} for the attribute type: {AttributeTypeName}, and there was multiple attributes of the same type.", nameof(IWarningLevelResolver), item.Key.Name);
				}

				if (defaultWarningLevel != WarningLevel.Default)
				{
					// This is very spammy. Only comment out when debugging
					//logger?.LogTrace("Obtained default value for ({Property}) via the attribute ({AttributeType}).", mi.Name, item.Key.Name);
					break;
				}
			}

			return defaultWarningLevel;
		}

		#endregion

		#region -- Private API --

		/// <summary>
		/// General purpose resolver that will resolve a warning based off of the precedence of 1. locally set in the <see cref="CppCompileWarnings"/> object; 2. utilize the parent if it exists;
		/// </summary>
		/// <param name="parentWarningLevel">The parent <see cref="CppCompileWarnings"/> <see cref="WarningLevel"/>.</param>
		/// <param name="instanceWarningLevel">The instance <see cref="WarningLevel"/>.</param>
		/// <returns>The resolved warning level.</returns>
		private static WarningLevel ResolveWarning(WarningLevel? parentWarningLevel, WarningLevel instanceWarningLevel)
		{
			WarningLevel resolvedWarning = WarningLevel.Default;

			resolvedWarning.ApplyWarning(parentWarningLevel);
			resolvedWarning.ApplyWarning(instanceWarningLevel);

			return resolvedWarning;
		}

		/// <summary>
		/// Default settings for the no-arg constructor <see cref="CppCompileWarnings()"/>.
		/// </summary>
		/// <remarks>
		/// To have items automatically participate in default setting, use <see cref="BasicWarningLevelDefaultAttribute"/>, with <see cref="InitializationContext.Any"/> or <see cref="InitializationContext.Constructor"/>.
		/// </remarks>
		private void ApplyDefaults()
		{
			_logger?.LogTrace("Applying default C++ Compiler warnings for the default construction context.");

			foreach ((MemberInfo mi, List<WarningLevelDefaultAttribute> miAttr) in s_membersWithWarningLevelDefaultAttribute.Value)
			{
				WarningLevel defaultWarningLevel = WarningLevel.Default;
				defaultWarningLevel = CoalesceDefaultWarningFromMemberInfo(mi, miAttr, InitializationContext.Constructor, defaultWarningLevel, BuildContextProvider, _logger);

				SetWarningLevel(mi, this, defaultWarningLevel);
			}
		}

		#region -- Reflection helpers --

		private static List<(MemberInfo, List<TAttr>)> GetMembersWithAttributes<TAttr>(Type type, Type targetType) where TAttr : Attribute
		{
			List<(MemberInfo, List<TAttr>)> list = [];

			void TryAddMemberInfo(MemberInfo mi, Type memberType)
			{
				if (memberType == targetType)
				{
					IEnumerable<TAttr> attrs = mi.GetCustomAttributes<TAttr>();
					if (attrs.Any())
					{
						list.Add((mi, attrs.ToList()));
					}
				}
			}

			BindingFlags flags = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
			foreach (PropertyInfo prop in type.GetProperties(flags))
			{
				TryAddMemberInfo(prop, prop.PropertyType);
			}

			foreach (FieldInfo field in type.GetFields(flags))
			{
				TryAddMemberInfo(field, field.FieldType);
			}

			return list;
		}

		private static void SetWarningLevel(MemberInfo member, object instance, WarningLevel value)
		{
			switch (member)
			{
				case PropertyInfo pi:
					pi.SetValue(instance, value);
					break;
				case FieldInfo fi:
					fi.SetValue(instance, value);
					break;
			}
		}

		private static WarningLevel GetCurrentWarningLevel(MemberInfo member, object instance)
		{
			object? rawValue = member switch
			{
				PropertyInfo pi => pi.GetValue(instance),
				FieldInfo fi => fi.GetValue(instance),
				_ => null
			};

			return rawValue != null ? (WarningLevel)rawValue : WarningLevel.Default;
		}

		#endregion

		#endregion -- Private API --

		#region -- Internal & Private Instance State --

		private readonly ILogger? _logger;
		private BuildSystemContext BuildContextProvider { get; init; }
		internal ReadOnlyCppCompileWarnings? ParentCppCompileWarnings { get; private set; }

		#endregion -- Internal & Private Instance State --
	}
}
