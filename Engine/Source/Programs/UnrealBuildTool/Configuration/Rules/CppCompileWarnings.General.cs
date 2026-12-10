// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool.Configuration.CompileWarnings;

namespace UnrealBuildTool
{
	/// <summary>
	/// C++ compiler warning settings -- general and environment warnings (partial of <see cref="CppCompileWarnings"/>).
	/// </summary>
	public partial class CppCompileWarnings
	{
		/// <summary>
		/// Forces shadow variable warnings to be treated as errors on platforms that support it.
		/// MSVC - 
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4456
		///		4456 - declaration of 'LocalVariable' hides previous local declaration
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4458
		///		4458 - declaration of 'parameter' hides class member
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4459
		///		4459 - declaration of 'LocalVariable' hides global declaration
		///	Clang - 
		///		 https://clang.llvm.org/docs/DiagnosticsReference.html#wshadow
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine("-ShadowVariableErrors", Value = nameof(WarningLevel.Error))]
		[CommandLine]
		[WarningsMSCV(["/wd4456", "/wd4458", "/wd4459"], null, ["/we4456", "/we4458", "/we4459"])]
		[ShadowVariableWarningsClangToolChain(["-Wno-shadow"], ["-Wshadow", "-Wno-error=shadow"], ["-Wshadow"])]
		[VersionWarningLevelDefault(WarningLevel.Warning, BuildSettingsVersion.V1, BuildSettingsVersion.Latest, InitializationContext.Constructor)]
		[VersionWarningLevelDefault(WarningLevel.Warning, BuildSettingsVersion.V1, BuildSettingsVersion.V1, InitializationContext.Target)]
		[VersionWarningLevelDefault(WarningLevel.Error, BuildSettingsVersion.V2, BuildSettingsVersion.Latest, InitializationContext.Target)]
		public WarningLevel ShadowVariableWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ShadowVariableWarningLevel, _shadowVariableWarningLevel);
			set => _shadowVariableWarningLevel = value;
		}
		private WarningLevel _shadowVariableWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat unsafe type casts as on platforms that support it (e.g., double->float or int64->int32)
		/// MSVC - 
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-levels-3-and-4-c4244
		///		4244 - conversion from 'type1' to 'type2', possible loss of data
		///		44244 - Note: The extra 4 is not a typo, /wLXXXX sets warning XXXX to level L
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-1-c4838
		///		4838 - conversion from 'type1' to 'type2' requires a narrowing conversion
		///		44838 - Note: The extra 4 is not a typo, /wLXXXX sets warning XXXX to level L
		///	Clang - 
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wfloat-conversion
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wimplicit-float-conversion
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wimplicit-int-conversion
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wc-11-narrowing
		///		
		///		To enable (too many hits right now)
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wshorten-64-to-32
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wsign-conversion
		/// </summary>
		/// <remarks>This should be kept in sync with PRAGMA_DISABLE_UNSAFE_TYPECAST_WARNINGS in ClangPlatformCompilerPreSetup.h</remarks>
		/// <remarks>Clang: "shorten-64-to-32"; too many hits right now, probably want it *soon*; "sign-conversion"; too many hits right now, probably want it eventually</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[UnsafeTypeCastWarningsVCToolChain(["/wd4244", "/wd4838"], ["/w44244", "/w44838"], ["/we4244", "/we4838"])]
		[WarningsClangToolChain(
			["-Wno-float-conversion", "-Wno-implicit-float-conversion", "-Wno-implicit-int-conversion", "-Wno-c++11-narrowing"],
			["-Wfloat-conversion", "-Wno-error=float-conversion", "-Wimplicit-float-conversion", "-Wno-error=implicit-float-conversion", "-Wimplicit-int-conversion", "-Wno-error=implicit-int-conversion", "-Wc++11-narrowing", "-Wno-error=c++11-narrowing"],
			["-Wfloat-conversion", "-Wimplicit-float-conversion", "-Wimplicit-int-conversion", "-Wc++11-narrowing"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UnsafeTypeCastWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnsafeTypeCastWarningLevel, _unsafeTypeCastWarningLevel);
			set => _unsafeTypeCastWarningLevel = value;
		}
		private WarningLevel _unsafeTypeCastWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat undefined identifiers in conditional expressions.
		/// MSVC - 
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4668 
		///		4668 - 'symbol' is not defined as a preprocessor macro, replacing with '0' for 'directives'
		///		44668 - Note: The extra 4 is not a typo, /wLXXXX sets warning XXXX to level L
		/// Clang - 
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wundef
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[UndefinedIdentifierWarningsVCToolChain(null, ["/w44668"], ["/we4668"])]
		[WarningsClangToolChain(null, ["-Wundef", "-Wno-error=undef"], ["-Wundef"])]
		[VersionWarningLevelDefault(WarningLevel.Off, BuildSettingsVersion.V1, BuildSettingsVersion.V5, InitializationContext.Any)]
		[VersionWarningLevelDefault(WarningLevel.Error, BuildSettingsVersion.V6, BuildSettingsVersion.Latest, InitializationContext.Any)]
		public WarningLevel UndefinedIdentifierWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UndefinedIdentifierWarningLevel, _undefinedIdentifierWarningLevel);
			set => _undefinedIdentifierWarningLevel = value;
		}
		private WarningLevel _undefinedIdentifierWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat unreachable code.
		/// MSVC - 
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4702 
		///		4702 - unreachable code
		///		44702 - Note: The extra 4 is not a typo, /wLXXXX sets warning XXXX to level L
		/// Clang - 
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunreachable-code-aggressive
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCToolChain(null, ["/w44702"], ["/we4702"])]
		[WarningsClangToolChain(null, ["-Wunreachable-code-aggressive", "-Wno-error=unreachable-code-aggressive"], ["-Wunreachable-code-aggressive"])]
		[VersionWarningLevelDefault(WarningLevel.Off, BuildSettingsVersion.V1, BuildSettingsVersion.V6, InitializationContext.Any)]
		[VersionWarningLevelDefault(WarningLevel.Error, BuildSettingsVersion.V7, BuildSettingsVersion.Latest, InitializationContext.Any)]
			public WarningLevel UnreachableCodeWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnreachableCodeWarningLevel, _unreachableCodeWarningLevel);
			set => _unreachableCodeWarningLevel = value;
		}
		private WarningLevel _unreachableCodeWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat unhandled enumerators in switches on enumeration-typed values.
		/// MSVC - 
		///		4061 - https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4061 
		///		44061 - Note: The extra 4 is not a typo, /wLXXXX sets warning XXXX to level L
		///	Clang - 
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wswitch-enum
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCToolChain(null, ["/w44061"], ["/we4061"])]
		[WarningsClangToolChain(null, ["-Wswitch-enum", "-Wno-error=switch-enum"], ["-Wswitch-enum"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel SwitchUnhandledEnumeratorWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.SwitchUnhandledEnumeratorWarningLevel, _switchUnhandledEnumeratorWarningLevel);
			set => _switchUnhandledEnumeratorWarningLevel = value;
		}
		private WarningLevel _switchUnhandledEnumeratorWarningLevel;

		/// <summary>
		/// The compiler detected a conversion from size_t to a smaller type.
		/// MSVC - 
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-3-c4267
		///		4267 - 'var' : conversion from 'size_t' to 'type', possible loss of data
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCToolChain(["/wd4267"], ["/w4267"], ["/we4267"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel ShortenSizeTToIntWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ShortenSizeTToIntWarningLevel, _shortenSizeTToIntWarningLevel);
			set => _shortenSizeTToIntWarningLevel = value;
		}
		private WarningLevel _shortenSizeTToIntWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat function pointer casts to an incompatible function type, potentially leading to undefined behavior.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wcast-function-type-mismatch
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-cast-function-type-mismatch"], ["-Wcast-function-type-mismatch", "-Wno-error=cast-function-type-mismatch"], ["-Wcast-function-type-mismatch"], [nameof(SpecializedFilters.AndroidNDKR28ToolChainVersionExclusion)])]
		[WarningsVCToolChain(null, ["/w44191"], ["/we4191"])]
		[VersionWarningLevelDefault(WarningLevel.Off, BuildSettingsVersion.V1, BuildSettingsVersion.V6, InitializationContext.Any)]
		[VersionWarningLevelDefault(WarningLevel.Error, BuildSettingsVersion.V7, BuildSettingsVersion.Latest, InitializationContext.Any)]
		public WarningLevel CastFunctionTypeMismatchWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.CastFunctionTypeMismatchWarningLevel, _castFunctionTypeMismatchWarningLevel);
			set => _castFunctionTypeMismatchWarningLevel = value;
		}
		private WarningLevel _castFunctionTypeMismatchWarningLevel;

		#region -- CppCompileEnvironment Settings

		/// <summary>
		/// Indicates what warning/error level to treat usages of functions, methods, or variables, that are marked as deprecated.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-declarations
		/// </summary>
		/// <remarks>Disable needed for wxWidgets.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration", Name = nameof(DeprecationWarningLevel))]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-deprecated-declarations"], ["-Wdeprecated-declarations", "-Wno-error=deprecated-declarations"], ["-Wdeprecated-declarations"])]
		[WarningsVCToolChain(["/wd4877", "/wd4996"], null, ["/we4877", "/we4996"])]
		[BasicWarningLevelDefault(WarningLevel.Warning)]
		public WarningLevel DeprecationWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeprecationWarningLevel, _deprecationWarningLevel);
			set => _deprecationWarningLevel = value;
		}
		private WarningLevel _deprecationWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of __DATE__ or __TIME__ as they prevent reproducible builds.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdate-time
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-date-time"], ["-Wdate-time", "-Wno-error=date-time"], ["-Wdate-time"], [nameof(StandardFilters.DeterministcFlagSetFilter)])]
		[WarningsMSCV(["/wd5048"], null, ["/we5048"], [nameof(StandardFilters.DeterministcFlagSetFilter)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DeterministicWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeterministicWarningLevel, _deterministicWarningLevel);
			set => _deterministicWarningLevel = value;
		}
		private WarningLevel _deterministicWarningLevel;

		#endregion -- CppCompileEnvironment Settings
	}
}
