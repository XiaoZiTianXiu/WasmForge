// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool.Configuration.CompileWarnings;

namespace UnrealBuildTool
{
	/// <summary>
	/// C++ compiler warning settings -- VC toolchain (clang-cl) warnings (partial of <see cref="CppCompileWarnings"/>).
	/// </summary>
	public partial class CppCompileWarnings
	{
		/// <summary>
		/// Indicates what warning/error level to treat unhandled enumerators in switches on enumeration-typed values.
		/// MSVC - 
		///		4061 - https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4061 
		///		44061 - Note: The extra 4 is not a typo, /wLXXXX sets warning XXXX to level L
		///	Clang - 
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wswitch-enum
		///	</summary>
		/// <remarks>
		/// This is a special case where we have a duplicate field for clang <see cref="CppCompileWarnings.SwitchUnhandledEnumeratorWarningLevel"/>.
		/// The reason for duplication is that the clang field will only participate in the shipping configuration, whereas the MSVC variant has been disabled in all.
		/// In order to ensure no change of behavior for MSVC toolchain within the clang compilation context, we will keep this in, and deprecate with assignments to the clang setting.
		/// </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-switch-enum"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel MSVCSwitchEnumWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.MSVCSwitchEnumWarningLevel, _msvcSwitchEnumWarningLevel);
			set => _msvcSwitchEnumWarningLevel = value;
		}
		private WarningLevel _msvcSwitchEnumWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat values that are computed, but not used (i.e.unnecessary evaluation of an rvalue or expression).
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-value
		/// </summary>
		/// <remarks>
		/// This is a special case where we have a duplicate field for clang <see cref="CppCompileWarnings.UnusedValueWarningLevel"/>.
		/// The reason for duplication is that the clang field will only participate in the shipping configuration, whereas the MSVC variant has been disabled in all.
		/// In order to ensure no change of behavior for MSVC toolchain within the clang compilation context, we will keep this in, and deprecate with assignments to the clang setting.
		/// -Wunused-result - we will always re-enable this as it's controlled by the same set. This will be moved out to a separate property. It is on by default, so it only must be re-enabled in the disable context.
		/// </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-unused-value", "-Wunused-result"], ["-Wunused-value", "-Wno-error=unused-value", "-Wunused-result"], ["-Wunused-value"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel MSVCUnusedValueWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.MSVCUnusedValueWarningLevel, _msvcUnusedValueWarningLevel);
			set => _msvcUnusedValueWarningLevel = value;
		}
		private WarningLevel _msvcUnusedValueWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of functions, methods, or variables, that are marked as deprecated.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-declarations
		/// </summary>
		/// <remarks>
		/// This is a special case where we have a duplicate field for clang <see cref="CppCompileWarnings.DeprecationWarningLevel"/>.
		/// The reason for duplication is that the clang field will be defaulted to WARNING in clang, but not for msvc which is disabled.
		/// In order to ensure no change of behavior for MSVC toolchain within the clang compilation context, we will keep this in, and deprecate with assignments to the clang setting.
		/// </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-deprecated-declarations"], ["-Wdeprecated-declarations", "-Wno-error=deprecated-declarations"], ["-Wdeprecated-declarations"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel MSVCDeprecationWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.MSVCDeprecationWarningLevel, _msvcDeprecationWarningLevel);
			set => _msvcDeprecationWarningLevel = value;
		}
		private WarningLevel _msvcDeprecationWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat warnings associated with Microsoft-specific language extensions and compatibility issues.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wmicrosoft
		/// </summary>
		/// <remarks>Allow Microsoft-specific syntax to slide, even though it may be non-standard.  Needed for Windows headers.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-microsoft"], ["-Wmicrosoft", "-Wno-error=microsoft"], ["-Wmicrosoft"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel MicrosoftGroupWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.MicrosoftGroupWarningLevel, _microsoftGroupWarningLevel);
			set => _microsoftGroupWarningLevel = value;
		}
		private WarningLevel _microsoftGroupWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat compatibility mods for clang, and how it searches for system headers.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wmsvc-include
		/// </summary>
		/// <remarks> Hack due to how we have our 'DummyPCH' wrappers setup when using unity builds.  This warning should not be disabled!</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-msvc-include"], ["-Wmsvc-include", "-Wno-error=msvc-include"], ["-Wmsvc-include"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel MSVCIncludeWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.MSVCIncludeWarningLevel, _msvcIncludeWarningLevel);
			set => _msvcIncludeWarningLevel = value;
		}
		private WarningLevel _msvcIncludeWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat improper or inconsistent usage of #pragma pack, which can lead to ABI/unexpected struct layouts.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wpragma-pack
		/// </summary>
		/// <remarks>
		/// This is disabled because clang explicitly warns about changing pack alignment in a header and not restoring it afterwards, which is something we do with the Pre/PostWindowsApi.h headers.
		/// @TODO clang: push/pop this in  Pre/PostWindowsApi.h headers instead?
		/// </remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-pragma-pack"], ["-Wpragma-pack", "-Wno-error=pragma-pack"], ["-Wpragma-pack"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel PragmaPackWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.PragmaPackWarningLevel, _pragmaPackWarningLevel);
			set => _pragmaPackWarningLevel = value;
		}
		private WarningLevel _pragmaPackWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat cases where operator new or operator delete is declared inline, leading to issues with memory allocdealloc across different translation units.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#winline-new-delete
		/// </summary>
		/// <remarks>@todo clang: We declare operator new as inline.  Clang doesn't seem to like that.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-inline-new-delete"], ["-Winline-new-delete", "-Wno-error=inline-new-delete"], ["-Winline-new-delete"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel InlineNewDeleteWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.InlineNewDeleteWarningLevel, _inlineNewDeleteWarningLevel);
			set => _inlineNewDeleteWarningLevel = value;
		}
		private WarningLevel _inlineNewDeleteWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat cases where function declarations and definitions have mismatched implicit exception qualifiers.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wimplicit-exception-spec-mismatch
		/// </summary>

		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-implicit-exception-spec-mismatch"], ["-Wimplicit-exception-spec-mismatch", "-Wno-error=implicit-exception-spec-mismatch"], ["-Wimplicit-exception-spec-mismatch"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel ImplicitExceptionSpecMismatchWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ImplicitExceptionSpecMismatchWarningLevel, _implicitExceptionSpecMismatchWarningLevel);
			set => _implicitExceptionSpecMismatchWarningLevel = value;
		}
		private WarningLevel _implicitExceptionSpecMismatchWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat cases when an expression that isn't explicitly a boolean is used in a boolean context.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wundefined-bool-conversion
		/// </summary>
		/// <remarks>Sometimes we compare 'this' pointers against nullptr, which Clang warns about by default.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-undefined-bool-conversion"], ["-Wundefined-bool-conversion", "-Wno-error=undefined-bool-conversion"], ["-Wundefined-bool-conversion"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UndefinedBoolConversionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UndefinedBoolConversionWarningLevel, _undefinedBoolConversionWarningLevel);
			set => _undefinedBoolConversionWarningLevel = value;
		}
		private WarningLevel _undefinedBoolConversionWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of string literals as writable char* (allowed in older c++), but has since been deprecated.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-writable-strings
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-deprecated-writable-strings"], ["-Wdeprecated-writable-strings", "-Wno-error=deprecated-writable-strings"], ["-Wdeprecated-writable-strings"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DeprecatedWriteableStringsWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeprecatedWriteableStringsWarningLevel, _deprecatedWriteableStringsWarningLevel);
			set => _deprecatedWriteableStringsWarningLevel = value;
		}
		private WarningLevel _deprecatedWriteableStringsWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat deprecated usages of the register storage class specifier.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdeprecated-register
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-deprecated-register"], ["-Wdeprecated-register", "-Wno-error=deprecated-register"], ["-Wdeprecated-register"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel DeprecatedRegisterWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DeprecatedRegisterWarningLevel, _deprecatedRegisterWarningLevel);
			set => _deprecatedRegisterWarningLevel = value;
		}
		private WarningLevel _deprecatedRegisterWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of logical operations and related parenthesis use. 
		///		e.g.   return false &amp;&amp; false || array[f.get()]; // expected-warning {{'&amp;&amp;' within '||'}} expected-note {{parentheses}}
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wlogical-op-parentheses
		/// </summary>
		/// <remarks>Disable needed for external headers we shan't change.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-logical-op-parentheses"], ["-Wlogical-op-parentheses", "-Wno-error=logical-op-parentheses"], ["-Wlogical-op-parentheses"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel LogicalOpParenthesesWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.LogicalOpParenthesesWarningLevel, _logicalOpParenthesesWarningLevel);
			set => _logicalOpParenthesesWarningLevel = value;
		}
		private WarningLevel _logicalOpParenthesesWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat occurrences where arithmetic operations are performed on nullptr.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wnull-arithmetic
		/// </summary>
		/// <remarks>Disable needed for external headers we shan't change.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-null-arithmetic"], ["-Wnull-arithmetic", "-Wno-error=null-arithmetic"], ["-Wnull-arithmetic"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel NullArithmeticWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.NullArithmeticWarningLevel, _nullArithmeticWarningLevel);
			set => _nullArithmeticWarningLevel = value;
		}
		private WarningLevel _nullArithmeticWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat cases where a function with C linkage has a return type that isn't compatible with C.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wreturn-type-c-linkage
		/// </summary>
		/// <remarks>Disable needed for PhysX.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-return-type-c-linkage"], ["-Wreturn-type-c-linkage", "-Wno-error=return-type-c-linkage"], ["-Wreturn-type-c-linkage"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel ReturnTypeCLinkageWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ReturnTypeCLinkageWarningLevel, _returnTypeCLinkageWarningLevel);
			set => _returnTypeCLinkageWarningLevel = value;
		}
		private WarningLevel _returnTypeCLinkageWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of attributes applied to a function or variable that are ignored.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wignored-attributes
		/// </summary>
		/// <remarks>Disable needed for nvtesslib.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-ignored-attributes"], ["-Wignored-attributes", "-Wno-error=ignored-attributes"], ["-Wignored-attributes"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel IgnoredAttributesWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.IgnoredAttributesWarningLevel, _ignoredAttributesWarningLevel);
			set => _ignoredAttributesWarningLevel = value;
		}
		private WarningLevel _ignoredAttributesWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat varaibles that are used before initialization.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wuninitialized
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-uninitialized"], ["-Wuninitialized", "-Wno-error=uninitialized"], ["-Wuninitialized"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UninitializedWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UninitializedWarningLevel, _uninitializedWarningLevel);
			set => _uninitializedWarningLevel = value;
		}
		private WarningLevel _uninitializedWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat functions with a non-void return type, but doesn't return a value in all code paths.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wreturn-type
		/// </summary>
		/// <remarks>Disable needed for external headers we shan't change.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-return-type"], ["-Wreturn-type", "-Wno-error=return-type"], ["-Wreturn-type"])]
		[VersionWarningLevelDefault(WarningLevel.Off, BuildSettingsVersion.V1, BuildSettingsVersion.V6, InitializationContext.Any)]
		[VersionWarningLevelDefault(WarningLevel.Error, BuildSettingsVersion.V7, BuildSettingsVersion.Latest, InitializationContext.Any)]
		public WarningLevel ReturnTypeWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ReturnTypeWarningLevel, _returnTypeWarningLevel);
			set => _returnTypeWarningLevel = value;
		}
		private WarningLevel _returnTypeWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat function parameters that are declared, but not used within the function body.
		/// MSVC - 
		///		https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-4-c4100
		///		4100 - 'identifier' : unreferenced formal parameter
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wunused-parameter
		/// </summary>
		/// <remarks>Unused function parameter. A lot are named 'bUnused'...</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsMSCV(["/wd4100"], ["/w44100"], ["/we4100"])]
		[WarningsVCClang(["-Wno-unused-parameter"], ["-Wunused-parameter", "-Wno-error=unused-parameter"], ["-Wunused-parameter"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel UnusedParameterWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.UnusedParameterWarningLevel, _unusedParameterWarningLevel);
			set => _unusedParameterWarningLevel = value;
		}
		private WarningLevel _unusedParameterWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat type qualifiers (const/volatile) that are applied to a pointer or ref, but are ignored due to not having an effect.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wignored-qualifiers
		/// </summary>
		/// <remarks>const ignored when returning by value e.g. 'const int foo() { return 4; }'.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-ignored-qualifiers"], ["-Wignored-qualifiers", "-Wno-error=ignored-qualifiers"], ["-Wignored-qualifiers"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel IgnoredQualifiersWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.IgnoredQualifiersWarningLevel, _ignoredQualifiersWarningLevel);
			set => _ignoredQualifiersWarningLevel = value;
		}
		private WarningLevel _ignoredQualifiersWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat occurrences of macro expansion resulting in a defined expression being used in an undefined manner.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wexpansion-to-defined
		/// </summary>
		/// <remarks>Usage of 'defined(X)' in a macro definition. Gives different results under MSVC.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-expansion-to-defined"], ["-Wexpansion-to-defined", "-Wno-error=expansion-to-defined"], ["-Wexpansion-to-defined"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel ExpansionToDefined
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ExpansionToDefined, _expansionToDefined);
			set => _expansionToDefined = value;
		}
		private WarningLevel _expansionToDefined;

		/// <summary>
		/// Indicates what warning/error level to treat comparisons of signed and unsigned integer types.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wsign-compare
		/// </summary>
		/// <remarks>Signed/unsigned comparison - millions of these.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-sign-compare"], ["-Wsign-compare", "-Wno-error=sign-compare"], ["-Wsign-compare"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel SignCompareWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.SignCompareWarningLevel, _signCompareWarningLevel);
			set => _signCompareWarningLevel = value;
		}
		private WarningLevel _signCompareWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat initializer lists used for structor or array missing one or more fields.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wmissing-field-initializers
		/// </summary>
		/// <remarks>Excessive warning, generated when you initialize with MyStruct A = {0};</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-missing-field-initializers"], ["-Wmissing-field-initializers", "-Wno-error=missing-field-initializers"], ["-Wmissing-field-initializers"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel MissingFieldInitializersWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.MissingFieldInitializersWarningLevel, _missingFieldInitializersWarningLevel);
			set => _missingFieldInitializersWarningLevel = value;
		}
		private WarningLevel _missingFieldInitializersWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of non-portable include paths.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wnonportable-include-path
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-nonportable-include-path"], ["-Wnonportable-include-path", "-Wno-error=nonportable-include-path"], ["-Wnonportable-include-path"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel NonPortableIncludePathWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.NonPortableIncludePathWarningLevel, _nonPortableIncludePathWarningLevel);
			set => _nonPortableIncludePathWarningLevel = value;
		}
		private WarningLevel _nonPortableIncludePathWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat preprocessor's token-pasting operator (##) is used incorrectly, resulting in ill-formed tokens after concatenation. 
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#winvalid-token-paste
		///	MASVC -
		///		https://learn.microsoft.com/en-us/cpp/preprocessor/token-pasting-operator-hash-hash?view=msvc-170
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-invalid-token-paste"], ["-Winvalid-token-paste", "-Wno-error=invalid-token-paste"], ["-Winvalid-token-paste"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel InvalidTokenPasteWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.InvalidTokenPasteWarningLevel, _invalidTokenPasteWarningLevel);
			set => _invalidTokenPasteWarningLevel = value;
		}
		private WarningLevel _invalidTokenPasteWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat arithmetic operations that are performed with a null pointer.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wnull-pointer-arithmetic
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-null-pointer-arithmetic"], ["-Wnull-pointer-arithmetic", "-Wno-error=null-pointer-arithmetic"], ["-Wnull-pointer-arithmetic"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel NullPointerArithmeticWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.NullPointerArithmeticWarningLevel, _nullPointerArithmeticWarningLevel);
			set => _nullPointerArithmeticWarningLevel = value;
		}
		private WarningLevel _nullPointerArithmeticWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat usages of constant values being used within a logical operation, which may lead to redundant logic evaluation.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wconstant-logical-operand
		/// </summary>
		/// <remarks>Triggered by || of two template-derived values inside a static_assert.</remarks>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-constant-logical-operand"], ["-Wconstant-logical-operand", "-Wno-error=constant-logical-operand"], ["-Wconstant-logical-operand"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel ConstantLogicalOperandWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.ConstantLogicalOperandWarningLevel, _constantLogicalOperandWarningLevel);
			set => _constantLogicalOperandWarningLevel = value;
		}
		private WarningLevel _constantLogicalOperandWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat assignments of enum types to a bit=field, which can lead to implicit conversations (causing unexpected results).
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wbitfield-enum-conversion
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-bitfield-enum-conversion"], ["-Wbitfield-enum-conversion", "-Wno-error=bitfield-enum-conversion"], ["-Wbitfield-enum-conversion"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel BitfieldEnumConversion
		{
			get => ResolveWarning(ParentCppCompileWarnings?.BitfieldEnumConversion, _bitfieldEnumConversion);
			set => _bitfieldEnumConversion = value;
		}
		private WarningLevel _bitfieldEnumConversion;

		/// <summary>
		/// Indicates what warning/error level to treat instances of pointer subtraction, where a pointer may be null.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wnull-pointer-subtraction
		/// </summary>
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-null-pointer-subtraction"], ["-Wnull-pointer-subtraction", "-Wno-error=null-pointer-subtraction"], ["-Wnull-pointer-subtraction"])]
		[BasicWarningLevelDefault(WarningLevel.Off)]
		public WarningLevel NullPointerSubtractionWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.NullPointerSubtractionWarningLevel, _nullPointerSubtractionWarningLevel);
			set => _nullPointerSubtractionWarningLevel = value;
		}
		private WarningLevel _nullPointerSubtractionWarningLevel;

		/// <summary>
		/// Indicates what warning/error level to treat dangling pointer usage.
		/// Clang -
		///		https://clang.llvm.org/docs/DiagnosticsReference.html#wdangling
		/// </summary>	
		[XmlConfigFile(Category = "BuildConfiguration")]
		[CommandLine]
		[WarningsVCClang(["-Wno-dangling"], ["-Wdangling", "-Wno-error=dangling"], ["-Wdangling"])]
		[VersionWarningLevelDefault(WarningLevel.Off, BuildSettingsVersion.V1, BuildSettingsVersion.V6, InitializationContext.Any)]
		[VersionWarningLevelDefault(WarningLevel.Error, BuildSettingsVersion.V7, BuildSettingsVersion.Latest, InitializationContext.Any)]
		public WarningLevel DanglingWarningLevel
		{
			get => ResolveWarning(ParentCppCompileWarnings?.DanglingWarningLevel, _danglingWarningLevel);
			set => _danglingWarningLevel = value;
		}
		private WarningLevel _danglingWarningLevel;

	}
}
