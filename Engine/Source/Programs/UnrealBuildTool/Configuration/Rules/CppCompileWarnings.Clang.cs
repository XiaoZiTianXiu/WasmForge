// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool.Configuration.CompileWarnings;

namespace UnrealBuildTool
{
	/// <summary>
	/// C++ compiler warning settings -- Clang compiler warnings (partial of <see cref="CppCompileWarnings"/>).
	/// </summary>
	public partial class CppCompileWarnings
	{
		/// <summary>
		/// Indicates what warning/error level to treat invocations to destructors that aren't virtual.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdelete-non-virtual-dtor
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[NonVCClangWarningsClangToolChain(["-Wno-delete-non-virtual-dtor"], ["-Wdelete-non-virtual-dtor", "-Wno-error=delete-non-virtual-dtor"], ["-Wdelete-non-virtual-dtor"])]
		[BasicWarningLevelDefault(WarningLevel.Error)]
		public WarningLevel DeleteNonVirtualDtorWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeleteNonVirtualDtorWarningLevel, _deleteNonVirtualDtorWarningLevel);
			set => _deleteNonVirtualDtorWarningLevel = value;
		}
		private WarningLevel _deleteNonVirtualDtorWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat implicit conversions betwen enums and integers.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wenum-conversion
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[NonVCClangWarningsClangToolChain(["-Wno-enum-conversion"], ["-Wenum-conversion", "-Wno-error=enum-conversion"], ["-Wenum-conversion"], null, ArgPosition.Beginning)]
		[BasicWarningLevelDefault(WarningLevel.Error)]
		public WarningLevel EnumConversionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.EnumConversionWarningLevel, _enumConversionWarningLevel);
			set => _enumConversionWarningLevel = value;
		}
		private WarningLevel _enumConversionWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat assignments of enum types to a bit=field, which can lead to implicit conversations (causing unexpected results).
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wbitfield-enum-conversion
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[NonVCClangWarningsClangToolChain(["-Wno-bitfield-enum-conversion"], ["-Wbitfield-enum-conversion", "-Wno-error=bitfield-enum-conversion"], ["-Wbitfield-enum-conversion"])]
		[BasicWarningLevelDefault(WarningLevel.Error)]
		public WarningLevel ClangBitfieldEnumConversion
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ClangBitfieldEnumConversion, _clangBitfieldEnumConversion);
			set => _clangBitfieldEnumConversion = value;
		}
		private WarningLevel _clangBitfieldEnumConversion;

		/// <summary>
		/// Indicates what warning/error level to treat conversions between enum types.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wenum-enum-conversion
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-enum-enum-conversion"], ["-Wenum-enum-conversion", "-Wno-error=enum-enum-conversion"], ["-Wenum-enum-conversion"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel EnumEnumConversionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.EnumEnumConversionWarningLevel, _enumEnumConversionWarningLevel);
			set => _enumEnumConversionWarningLevel = value;
		}
		private WarningLevel _enumEnumConversionWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat conversions between an enumeration and a floating-point type.
		/// Clang - 
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wenum-float-conversion
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-enum-float-conversion"], ["-Wenum-float-conversion", "-Wno-error=enum-float-conversion"], ["-Wenum-float-conversion"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel EnumFloatConversionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.EnumFloatConversionWarningLevel, _enumFloatConversionWarningLevel);
			set => _enumFloatConversionWarningLevel = value;
		}
		private WarningLevel _enumFloatConversionWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat ambiguous use of reversed operator overloads.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wambiguous-reversed-operator
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-ambiguous-reversed-operator"], ["-Wambiguous-reversed-operator", "-Wno-error=ambiguous-reversed-operator"], ["-Wambiguous-reversed-operator"], [nameof(FilterID.Cpp20Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel AmbiguousReversedOperatorWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.AmbiguousReversedOperatorWarningLevel, _ambiguousReversedOperatorWarningLevel);
			set => _ambiguousReversedOperatorWarningLevel = value;
		}
		private WarningLevel _ambiguousReversedOperatorWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat implicit conversions between two different anonymous enumerations
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-anon-enum-enum-conversion
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-deprecated-anon-enum-enum-conversion"], ["-Wdeprecated-anon-enum-enum-conversion", "-Wno-error=deprecated-anon-enum-enum-conversion"], ["-Wdeprecated-anon-enum-enum-conversion"], [nameof(FilterID.Cpp20Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DeprecatedAnonEnumEnumConversionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeprecatedAnonEnumEnumConversionWarningLevel, _deprecatedAnonEnumEnumConversionWarningLevel);
			set => _deprecatedAnonEnumEnumConversionWarningLevel = value;
		}
		private WarningLevel _deprecatedAnonEnumEnumConversionWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat deprecated usages of volatile (due to better alternatives like atomic operations).
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-volatile
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-deprecated-volatile"], ["-Wdeprecated-volatile", "-Wno-error=deprecated-volatile"], ["-Wdeprecated-volatile"], [nameof(FilterID.Cpp20Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DeprecatedVolatileWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeprecatedVolatileWarningLevel, _deprecatedVolatileWarningLevel);
			set => _deprecatedVolatileWarningLevel = value;
		}
		private WarningLevel _deprecatedVolatileWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat compairing function pointers with relational operators (&lt;,&gt;, etc), which is undefined behavior.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wordered-compare-function-pointers
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-ordered-compare-function-pointers"], ["-Wordered-compare-function-pointers", "-Wno-error=ordered-compare-function-pointers"], ["-Wordered-compare-function-pointers"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel OrderedCompareFunctionPointers
		{
			get => ResolveWarning(ParentCppCompileWarnings?.OrderedCompareFunctionPointers, _orderedCompareFunctionPointers);
			set => _orderedCompareFunctionPointers = value;
		}
		private WarningLevel _orderedCompareFunctionPointers;

		/// <summary>
		/// Indicates what warning/error level to treat bitwise operations are used where logical operators are likely intended.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wbitwise-instead-of-logical
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-bitwise-instead-of-logical"], ["-Wbitwise-instead-of-logical", "-Wno-error=bitwise-instead-of-logical"], ["-Wbitwise-instead-of-logical"], [nameof(FilterID.Version14Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel BitwiseInsteadOfLogicalWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.BitwiseInsteadOfLogicalWarningLevel, _bitwiseInsteadOfLogicalWarningLevel);
			set => _bitwiseInsteadOfLogicalWarningLevel = value;
		}
		private WarningLevel _bitwiseInsteadOfLogicalWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of a class where a deprecated copy constructor or copy assignment operator exists.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-copy
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-deprecated-copy"], ["-Wdeprecated-copy", "-Wno-error=deprecated-copy"], ["-Wdeprecated-copy"], [nameof(FilterID.Version16Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DeprecatedCopyWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeprecatedCopyWarningLevel, _deprecatedCopyWarningLevel);
			set => _deprecatedCopyWarningLevel = value;
		}
		private WarningLevel _deprecatedCopyWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of a class where a deprecated implicitly declared copy constructor or copy assignment operator exists.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-copy-with-user-provided-copy
		/// </summary>
		/// <remarks><see cref="ArgPosition.End"/> due to it's relation to <see cref="DeprecatedCopyWarningLevel"/>.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-deprecated-copy-with-user-provided-copy"], ["-Wdeprecated-copy-with-user-provided-copy", "-Wno-error=deprecated-copy-with-user-provided-copy"], ["-Wdeprecated-copy-with-user-provided-copy"], [nameof(FilterID.Version16Min)], ArgPosition.End)]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DeprecatedCopyWithUserProvidedCopyWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeprecatedCopyWithUserProvidedCopyWarningLevel, _deprecatedCopyWithUserProvidedCopyWarningLevel);
			set => _deprecatedCopyWithUserProvidedCopyWarningLevel = value;
		}
		private WarningLevel _deprecatedCopyWithUserProvidedCopyWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat invalid, unevaluated strings.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#winvalid-unevaluated-string
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-invalid-unevaluated-string"], ["-Winvalid-unevaluated-string", "-Wno-error=invalid-unevaluated-string"], ["-Winvalid-unevaluated-string"], [nameof(SpecializedFilters.AndroidNDKR26ToolChainVersionExclusion)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel InvalidUnevaluatedStringWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.InvalidUnevaluatedStringWarningLevel, _invalidUnevaluatedStringWarningLevel);
			set => _invalidUnevaluatedStringWarningLevel = value;
		}
		private WarningLevel _invalidUnevaluatedStringWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat infinity macros, and subsequent undefined behavior.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wnan-infinity-disabled
		/// </summary>
		/// <remarks>
		/// We use the NAN macro in a few places to initialize floats while we also set -ffast-math, which disables NaN support. 
		/// It could be easily fixed in the engine, but would create the risk of Win64 building fine and the code failing just on Clang-based platforms. 
		/// We tend to use NAN just as a bit pattern, and not rely on it in calculations, so it should be reasonably safe to disable.
		/// </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-nan-infinity-disabled"], ["-Wnan-infinity-disabled", "-Wno-error=nan-infinity-disabled"], ["-Wnan-infinity-disabled"], [nameof(FilterID.Version18Point1Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel NaNInfinityDisabledWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.NaNInfinityDisabledWarningLevel, _nanInfinityDisabledWarningLevel);
			set => _nanInfinityDisabledWarningLevel = value;
		}
		private WarningLevel _nanInfinityDisabledWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat extra qualifications.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wextra-qualification
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-extra-qualification"], ["-Wextra-qualification", "-Wno-error=extra-qualification"], ["-Wextra-qualification"], [nameof(FilterID.Version19Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel LevelExtraQualificationWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.LevelExtraQualificationWarningLevel, _levelExtraQualificationWarningLevel);
			set => _levelExtraQualificationWarningLevel = value;
		}
		private WarningLevel _levelExtraQualificationWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat templates used without specifying the required template arguments, such as missing parameter packs (&lt;...&gt;) after the template keyword.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wmissing-template-arg-list-after-template-kw
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-missing-template-arg-list-after-template-kw"], ["-Wmissing-template-arg-list-after-template-kw", "-Wno-error=missing-template-arg-list-after-template-kw"], ["-Wmissing-template-arg-list-after-template-kw"], [nameof(SpecializedFilters.AndroidNDKR28ToolChainVersionExclusion)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel MissingTemplateArgListAfterTemplateWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.MissingTemplateArgListAfterTemplateWarningLevel, _missingTemplateArgListAfterTemplateWarningLevel);
			set => _missingTemplateArgListAfterTemplateWarningLevel = value;
		}
		private WarningLevel _missingTemplateArgListAfterTemplateWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat gnu string literal operator templates.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wgnu-string-literal-operator-template
		/// </summary>
		/// <remarks>We use this feature to allow static FNames.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-gnu-string-literal-operator-template"], ["-Wgnu-string-literal-operator-template", "-Wno-error=gnu-string-literal-operator-template"], ["-Wgnu-string-literal-operator-template"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel GNUStringLiteralOperatorTemplateWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.GNUStringLiteralOperatorTemplateWarningLevel, _gnuStringLiteralOperatorTemplateWarningLevel);
			set => _gnuStringLiteralOperatorTemplateWarningLevel = value;
		}
		private WarningLevel _gnuStringLiteralOperatorTemplateWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat inconsistent missing overrides.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#winconsistent-missing-override
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-inconsistent-missing-override"], ["-Winconsistent-missing-override", "-Wno-error=inconsistent-missing-override"], ["-Winconsistent-missing-override"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel InconsistentMissingOverrideWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.InconsistentMissingOverrideWarningLevel, _inconsistentMissingOverrideWarningLevel);
			set => _inconsistentMissingOverrideWarningLevel = value;
		}
		private WarningLevel _inconsistentMissingOverrideWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat incorrect usages of std::offsetof, such as with non-POD types, where behavior is undefined.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#winvalid-offsetof
		/// </summary>
		/// <remarks>Needed to suppress warnings about using offsetof on non-POD types.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-invalid-offsetof"], ["-Winvalid-offsetof", "-Wno-error=invalid-offsetof"], ["-Winvalid-offsetof"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel InvalidOffsetWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.InvalidOffsetWarningLevel, _invalidOffsetOfWarningLevel);
			set => _invalidOffsetOfWarningLevel = value;
		}
		private WarningLevel _invalidOffsetOfWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat switch related warnings.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wswitch
		/// </summary>
		/// <remarks>This hides the "enumeration value 'XXXXX' not handled in switch [-Wswitch]" warnings - we should maybe remove this at some point and add UE_LOG(, Fatal, ) to default cases.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-switch"], ["-Wswitch", "-Wno-error=switch"], ["-Wswitch"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel SwitchWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.SwitchWarningLevel, _switchWarningLevel);
			set => _switchWarningLevel = value;
		}
		private WarningLevel _switchWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat tautological comparisons (i.e. obvious comparisons that are always guaranteed).
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wtautological-compare
		/// </summary>
		/// <remarks>This hides the "warning : comparison of unsigned expression &lt; 0 is always false" type warnings due to constant comparisons, which are possible with template arguments/</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-tautological-compare"], ["-Wtautological-compare", "-Wno-error=tautological-compare"], ["-Wtautological-compare"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel TautologicalCompareWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.TautologicalCompareWarningLevel, _tautologicalCompareWarningLevel);
			set => _tautologicalCompareWarningLevel = value;
		}
		private WarningLevel _tautologicalCompareWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat unknown pragmas with.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunknown-pragmas
		/// </summary>
		/// <remarks>Slate triggers this (with its optimize on/off pragmas).</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-unknown-pragmas"], ["-Wunknown-pragmas", "-Wno-error=unknown-pragmas"], ["-Wunknown-pragmas"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UnknownPragmasWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnknownPragmasWarningLevel, _unknownPragmasWarningLevel);
			set => _unknownPragmasWarningLevel = value;
		}
		private WarningLevel _unknownPragmasWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat unused symbols.
		/// Clang - 
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-but-set-variable
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-but-set-parameter
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-function
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-lambda-capture
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-local-typedef
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-private-field
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-variable
		/// </summary>
		/// <remarks>
		/// unused-function: This will hide the warnings about static functions in headers that aren't used in every single .cpp file.
		/// unused-lambda-capture: Suppressed because capturing of compile-time constants is seemingly inconsistent. And MSVC doesn't do that.
		/// unused-local-typedef: Clang is being overly strict here? PhysX headers trigger this.
		/// unused-private-field: This will prevent the issue of warnings for unused private variables. MultichannelTcpSocket.h triggers this, possibly more.
		/// </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(
		["-Wno-unused-but-set-variable", "-Wno-unused-but-set-parameter", "-Wno-unused-function", "-Wno-unused-lambda-capture", "-Wno-unused-local-typedef", "-Wno-unused-private-field", "-Wno-unused-variable"],
		["-Wunused-but-set-variable", "-Wno-error=unused-but-set-variable", "-Wunused-but-set-parameter", "-Wno-error=unused-but-set-parameter", "-Wunused-function", "-Wno-error=unused-function", "-Wunused-lambda-capture", "-Wno-error=unused-lambda-capture", "-Wunused-local-typedef", "-Wno-error=unused-local-typedef", "-Wunused-private-field", "-Wno-error=unused-private-field", "-Wunused-variable", "-Wno-error=unused-variable"],
		["-Wunused-but-set-variable", "-Wunused-but-set-parameter", "-Wunused-function", "-Wunused-lambda-capture", "-Wunused-local-typedef", "-Wunused-private-field", "-Wunused-variable"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UnusedWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnusedWarningLevel, _unusedWarningLevel);
			set => _unusedWarningLevel = value;
		}
		private WarningLevel _unusedWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat unused function templates.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-template
		/// </summary>
		/// <remarks>Unreal Engine relies on this heavily, so it should probably stay off.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-unused-template"], ["-Wunused-template", "-Wno-error=unused-template"], ["-Wunused-template"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UnusedTemplateWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnusedTemplateWarningLevel, _unusedTemplateWarningLevel);
			set => _unusedTemplateWarningLevel = value;
		}
		private WarningLevel _unusedTemplateWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat undefined templates for variables.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wundefined-var-template
		/// </summary>
		/// <remarks>Not a good warning to be disabling.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-undefined-var-template"], ["-Wundefined-var-template", "-Wno-error=undefined-var-template"], ["-Wundefined-var-template"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UndefinedVarTemplateWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UndefinedVarTemplateWarningLevel, _undefinedVarTemplateWarningLevel);
			set => _undefinedVarTemplateWarningLevel = value;
		}
		private WarningLevel _undefinedVarTemplateWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat profile instructions.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wprofile-instr-out-of-date
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wprofile-instr-unprofiled
		/// </summary>
		/// <remarks> Clang emits warnings for each compiled object file that doesn't have a matching entry in the profile data. This can happen when the profile data is older than the binaries we're compiling. Disable these warnings.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-profile-instr-out-of-date", "-Wno-profile-instr-unprofiled"], ["-Wprofile-instr-out-of-date", "-Wno-error=profile-instr-out-of-date", "-Wprofile-instr-unprofiled", "-Wno-error=profile-instr-unprofiled"], ["-Wprofile-instr-out-of-date", "-Wprofile-instr-unprofiled"], [nameof(StandardFilters.PGOOptimizedFilter)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel ProfileInstructWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ProfileInstructWarningLevel, _profileInstructWarningLevel);
			set => _profileInstructWarningLevel = value;
		}
		private WarningLevel _profileInstructWarningLevel;

		/// <summary>
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wbackend-plugin
		/// </summary>
		/// <remarks>Apparently there can be hashing conflicts with PGO which can result in: 'Function control flow change detected (hash mismatch)' warnings. </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-backend-plugin"], ["-Wbackend-plugin", "-Wno-error=backend-plugin"], ["-Wbackend-plugin"], [nameof(StandardFilters.PGOOptimizedFilter)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel BackendPluginWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.BackendPluginWarningLevel, _backendPluginWarningLevel);
			set => _backendPluginWarningLevel = value;
		}
		private WarningLevel _backendPluginWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat values that are computed, but not used (i.e.unnecessary evaluation of an rvalue or expression).
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-value
		/// </summary>
		/// <remarks>
		/// Shipping builds will cause -Wno-unused-value to warn with "ensure", so disable only in those case.
		/// -Wunused-result - we will always re-enable this as it's controlled by the same set. This will be moved out to a separate property. It is on by default, so it only must be re-enabled in the disable context.
		/// </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[UnusedValueClangToolChain(["-Wno-unused-value", "-Wunused-result"], ["-Wunused-value", "-Wno-error=unused-value", "-Wunused-result"], ["-Wunused-value"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UnusedValueWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnusedValueWarningLevel, _unusedValueWarningLevel);
			set => _unusedValueWarningLevel = value;
		}
		private WarningLevel _unusedValueWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat implicit conversaion losses for integer precision.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wshorten-64-to-32
		/// </summary>
		/// <remarks>-Wimplicit-int-conversion also controls -Wshorten-64-to-32 as of clang 19.</remarks>
		/// <remarks><see cref="ArgPosition.End"/> due to it's relation to <see cref="UnsafeTypeCastWarningLevel"/>.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-shorten-64-to-32"], ["-Wshorten-64-to-32", "-Wno-error=shorten-64-to-32"], ["-Wshorten-64-to-32"], [nameof(FilterID.Version19Min)], ArgPosition.End)]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel Shorten64To32WarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.Shorten64To32WarningLevel, _shorten64To32WarningLevel);
			set => _shorten64To32WarningLevel = value;
		}
		private WarningLevel _shorten64To32WarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat incorrect extern template declarations.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdllexport-explicit-instantiation-decl
		/// </summary>
		/// <remarks>The code base contains lots of places where we do "extern template X_API class ..." and we want to keep doing that to reduce compile times.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-dllexport-explicit-instantiation-decl"], ["-Wdllexport-explicit-instantiation-decl", "-Wno-error=dllexport-explicit-instantiation-decl"], ["-Wdllexport-explicit-instantiation-decl"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DllExportExplicitInstantiationDeclWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DllExportExplicitInstantiationDeclWarningLevel, _dllExportExplicitInstantiationDeclWarningLevel);
			set => _dllExportExplicitInstantiationDeclWarningLevel = value;
		}
		private WarningLevel _dllExportExplicitInstantiationDeclWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat nontrivial memory access.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wnontrivial-memaccess
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsClangToolChain(["-Wno-nontrivial-memaccess"], ["-Wnontrivial-memaccess", "-Wno-error=nontrivial-memaccess"], ["-Wnontrivial-memaccess"], [nameof(FilterID.Version20Min)])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel NonTrivialMemAccessWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.NonTrivialMemAccessWarningLevel, _nonTrivialMemAccessWarningLevel);
			set => _nonTrivialMemAccessWarningLevel = value;
		}
		private WarningLevel _nonTrivialMemAccessWarningLevel;

	}
}
