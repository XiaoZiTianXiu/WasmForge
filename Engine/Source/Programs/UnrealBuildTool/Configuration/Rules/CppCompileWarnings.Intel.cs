// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool.Configuration.CompileWarnings;

namespace UnrealBuildTool
{
	/// <summary>
	/// C++ compiler warning settings -- Intel compiler warnings (partial of <see cref="CppCompileWarnings"/>).
	/// </summary>
	public partial class CppCompileWarnings
	{
		/// <summary>
		/// Indicates what warning/error level to treat instances of mismatched printf style format specifiers.
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-format"], ["-Wformat", "-Wno-error=format"], ["-Wformat"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel FormatWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.FormatWarningLevel, _formatWarningLevel);
			set => _formatWarningLevel = value;
		}
		private WarningLevel _formatWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat instances of implicit int conversion.
		/// Clang - https://clang.llvm.org/docs/DiagnosticsReference.html#wimplicit-int-conversion
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-implicit-int-conversion"], ["-Wimplicit-int-conversion", "-Wno-error=implicit-int-conversion"], ["-Wimplicit-int-conversion"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel ImplicitIntConversionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ImplicitIntConversionWarningLevel, _implicitIntConversionWarningLevel);
			set => _implicitIntConversionWarningLevel = value;
		}
		private WarningLevel _implicitIntConversionWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat assignment of a constant value to a bit-field too narrow to represent it (e.g. a single-bit bit-field).
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-single-bit-bitfield-constant-conversion"], ["-Wsingle-bit-bitfield-constant-conversion", "-Wno-error=single-bit-bitfield-constant-conversion"], ["-Wsingle-bit-bitfield-constant-conversion"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel SingleBitfieldConstantConversionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.SingleBitfieldConstantConversionWarningLevel, _singleBitfieldConstantConversionWarningLevel);
			set => _singleBitfieldConstantConversionWarningLevel = value;
		}
		private WarningLevel _singleBitfieldConstantConversionWarningLevel;

		/// <summary>
		/// 
		/// Clang - https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-command-line-argument
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-unused-command-line-argument"], ["-Wunused-command-line-argument", "-Wno-error=unused-command-line-argument"], ["-Wunused-command-line-argument"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UnusedCommandLineArgumentWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnusedCommandLineArgumentWarningLevel, _unusedCommandLineArgumentWarningLevel);
			set => _unusedCommandLineArgumentWarningLevel = value;
		}
		private WarningLevel _unusedCommandLineArgumentWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat instances of malformed comments.
		///  Clang - https://clang.llvm.org/docs/DiagnosticsReference.html#wcomment
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-comment"], ["-Wcomment", "-Wno-error=comment"], ["-Wcomment"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel CommentWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.CommentWarningLevel, _commentWarningLevel);
			set => _commentWarningLevel = value;
		}
		private WarningLevel _commentWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat instances of copy construct in range loop iteration.
		///  Clang - https://clang.llvm.org/docs/DiagnosticsReference.html#wrange-loop-construct
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-range-loop-construct"], ["-Wrange-loop-construct", "-Wno-error=range-loop-construct"], ["-Wrange-loop-construct"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel RangeLoopConstructWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.RangeLoopConstructWarningLevel, _rangeLoopConstructWarningLevel);
			set => _rangeLoopConstructWarningLevel = value;
		}
		private WarningLevel _rangeLoopConstructWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat instances where a #pragma once is used in a source file instead of a header.
		/// Clang - https://clang.llvm.org/docs/DiagnosticsReference.html#wpragma-once-outside-header
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-pragma-once-outside-header"], ["-Wpragma-once-outside-header", "-Wno-error=pragma-once-outside-header"], ["-Wpragma-once-outside-header"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel PragmaOnceOutsideHeaderWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.PragmaOnceOutsideHeaderWarningLevel, _pragmaOnceOutsideHeaderWarningLevel);
			set => _pragmaOnceOutsideHeaderWarningLevel = value;
		}
		private WarningLevel _pragmaOnceOutsideHeaderWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat instances where the logical NOT operator (!) is used in a way that's ambiguous with respect to parentheses.
		/// Clang - https://clang.llvm.org/docs/DiagnosticsReference.html#wlogical-not-parentheses
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-logical-not-parentheses"], ["-Wlogical-not-parentheses", "-Wno-error=logical-not-parentheses"], ["-Wlogical-not-parentheses"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel LogicalNotParenthesesWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.LogicalNotParenthesesWarningLevel, _logicalNotParenthesesWarningLevel);
			set => _logicalNotParenthesesWarningLevel = value;
		}
		private WarningLevel _logicalNotParenthesesWarningLevel;

		/// <summary>
		///  Indicates what warning/error level to treat instances where a C++20 feature is being used, but compiling with an older standard.
		/// Clang - https://clang.llvm.org/docs/DiagnosticsReference.html#wc-20-extensions
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsIntelCompiler(["-Wno-c++20-extensions"], ["-Wc++20-extensions", "-Wno-error=c++20-extensions"], ["-Wc++20-extensions"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel Cpp20ExtensionsWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.Cpp20ExtensionsWarningLevel, _cpp20ExtensionsWarningLevel);
			set => _cpp20ExtensionsWarningLevel = value;
		}
		private WarningLevel _cpp20ExtensionsWarningLevel;
	}
}
