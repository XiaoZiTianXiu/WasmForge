// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// FRegexPattern and FRegexMatcher on Wasm without ICU (the default; a build with -WasmICU uses ICU's): the browser's own regular
// expression engine (RegExp) runs them, so no regex code or data is in the module. Patterns use ICU's syntax, which this file translates to RegExp's
// unicode sets mode (flag "v") so both match alike: Unicode \w \d \s \b, ICU's line terminators for . ^ $, \A \z \Z \R \h \v,
// \X, \Q...\E, \x{...}, octal escapes, escaped letters as literals, inline flags (?ismx-ismx) and (?i:...), set intersection
// and subtraction, POSIX classes in sets, property names, and atomic groups and possessive quantifiers (RegExp has neither:
// they become a capturing lookahead and a back reference to it, which the group numbering hides). A back reference to a
// group that took no part matches empty, as in RegExp (ICU fails it). Property names take RegExp's spelling (ICU's loose matching of case, spaces and
// underscores is not modelled; a bare script name such as Latin is accepted). \G, \N{name} and the w flag (UAX #29 word
// boundaries) are not supported: such a pattern is not valid. Offsets are UTF-16 code units, as FString's (TCHAR is char16_t
// on Wasm). Each thread keeps its own compiled patterns, since JavaScript objects cannot be shared between the module's threads.

#include "CoreTypes.h"
#include "Containers/UnrealString.h"

#if !UE_ENABLE_ICU
#include "Internationalization/Regex.h"
#include "Containers/StringConv.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"
#include "Misc/Parse.h"
#include <atomic>
#include <emscripten/emscripten.h>

static_assert(sizeof(TCHAR) == sizeof(char16_t), "RegExp offsets are UTF-16 code units, the same as FString's only when TCHAR is UTF-16");

// Installs globalThis.__ueRegex in the calling thread: the ICU-to-RegExp translator, the compiled pattern cache and the matcher.
// Every backslash the JavaScript strings hold is written four times: the C++ string literal halves them, and emscripten turns
// each remaining pair into one when it reads the EM_JS body from the module.
EM_JS(void, WasmRegex_Install, (), {
	if (globalThis.__ueRegex) { return; }
	// ICU's line terminators, its \w and its \s (the White_Space property)
	var LT = "\\\\n\\\\x0B\\\\f\\\\r\\\\u0085\\\\u2028\\\\u2029";
	var W = "\\\\p{Alphabetic}\\\\p{M}\\\\p{Nd}\\\\p{Pc}\\\\u200C\\\\u200D";
	var WC = "[" + W + "]";
	var SP = "\\\\p{White_Space}";
	var EndBeforeTerminator = "(?:(?![\\\\s\\\\S])|(?=\\\\r\\\\n(?![\\\\s\\\\S]))|(?<!\\\\r)(?=\\\\n(?![\\\\s\\\\S]))|(?=[\\\\x0B\\\\f\\\\r\\\\u0085\\\\u2028\\\\u2029](?![\\\\s\\\\S])))";
	var StartOfLine = "(?:(?<![\\\\s\\\\S])|(?<=[" + LT + "])(?<!\\\\r(?=\\\\n))(?=[\\\\s\\\\S]))";
	// \X: an extended grapheme cluster (UAX #29): CR LF or a lone control; else a regional indicator pair, an emoji ZWJ
	// sequence, a Hangul syllable sequence or any other character (a lone mark too), with its extending marks, spacing marks
	// and ZWJ. Matched atomically, as ICU does
	var Grapheme = "(?:\\\\r\\\\n|[\\\\p{Cc}\\\\p{Zl}\\\\p{Zp}]|(?:\\\\p{Regional_Indicator}\\\\p{Regional_Indicator}"
		+ "|\\\\p{Extended_Pictographic}(?:[\\\\p{Grapheme_Extend}\\\\p{Emoji_Modifier}]*\\\\u200D\\\\p{Extended_Pictographic})*"
		+ "|[\\\\u1100-\\\\u115F\\\\uA960-\\\\uA97C]*(?:[\\\\uAC00-\\\\uD7A3]|[\\\\u1160-\\\\u11A7\\\\uD7B0-\\\\uD7C6])[\\\\u1160-\\\\u11A7\\\\uD7B0-\\\\uD7C6]*[\\\\u11A8-\\\\u11FF\\\\uD7CB-\\\\uD7FB]*"
		+ "|[\\\\u1100-\\\\u115F\\\\uA960-\\\\uA97C]+|[\\\\u11A8-\\\\u11FF\\\\uD7CB-\\\\uD7FB]+|[^\\\\p{Cc}\\\\p{Zl}\\\\p{Zp}])[\\\\p{Grapheme_Extend}\\\\p{Emoji_Modifier}\\\\p{Mc}\\\\u200D]*)";
	var EndOfLine = "(?:(?=[\\\\x0B\\\\f\\\\r\\\\u0085\\\\u2028\\\\u2029])|(?<!\\\\r)(?=\\\\n)|(?![\\\\s\\\\S]))";
	var Posix = { alpha: "\\\\p{Alphabetic}", digit: "\\\\p{Nd}", alnum: "[\\\\p{Alphabetic}\\\\p{Nd}]", upper: "\\\\p{Uppercase}",
		lower: "\\\\p{Lowercase}", space: "\\\\p{White_Space}", blank: "[\\\\t\\\\p{Zs}]", punct: "\\\\p{P}", cntrl: "\\\\p{Cc}",
		xdigit: "[\\\\p{Nd}\\\\p{Hex_Digit}]", word: WC, graph: "[^\\\\p{White_Space}\\\\p{Cc}\\\\p{Cs}\\\\p{Cn}]",
		print: "[[[^\\\\p{White_Space}\\\\p{Cc}\\\\p{Cs}\\\\p{Cn}][\\\\t\\\\p{Zs}]]--\\\\p{Cc}]" };
	// Capture groups are written as markers (private use characters) and numbered at the end, so that groups added for atomic
	// groups, possessive quantifiers and \X can wrap text already written; the user's group numbers map onto them
	var OPEN = String.fromCharCode(0xE000), REF = String.fromCharCode(0xE001), END = String.fromCharCode(0xE002);
	var Markers = new RegExp("[\\\\uE000\\\\uE001]([^\\\\uE002]*)\\\\uE002", "g");
	var Cache = new Map();
	var Properties = new Map();
	var TextId = -1, Text = "", SliceBegin = -1, SliceEnd = -1, Slice = "";

	function Fail(What) { throw new SyntaxError(What); }
	function Hex(C) { return "\\\\u{" + C.toString(16) + "}"; }
	function IsDigits(S) { if (!S.length) { return false; } for (var I = 0; I < S.length; ++I) { var C = S.charCodeAt(I); if (C < 48 || C > 57) { return false; } } return true; }
	function IsAlnum(C) { return (C >= 48 && C <= 57) || (C >= 65 && C <= 90) || (C >= 97 && C <= 122); }
	// A code point as a literal: letters, digits and non-ASCII as themselves, everything else (syntax characters) escaped
	function Lit(C) { return (IsAlnum(C) || (C >= 128 && (C < 0xD800 || C > 0xDFFF) && (C < 0xE000 || C > 0xE002))) ? String.fromCodePoint(C) : Hex(C); }
	// ICU takes script names without "Script=" (\p{Latin}); RegExp needs it
	function Property(Name, Neg) {
		var Known = Properties.get(Name);
		if (Known === undefined) {
			Known = Name;
			try { new RegExp("\\\\p{" + Name + "}", "v"); } catch (E1) { Known = "Script=" + Name; }
			Properties.set(Name, Known);
		}
		return (Neg ? "\\\\P{" : "\\\\p{") + Known + "}";
	}

	function Translate(Src, CaseInsensitive, TotalGroups, CountOnly) {
		var Pos = 0, Len = Src.length, Out = "", Groups = 0, Names = [], Slots = [], AtomStart = 0;
		var Flags = "dgv" + (CaseInsensitive ? "i" : "");
		// The flags in effect (s, x, m: translated here; i: RegExp modifier groups) and the modifier groups to close at the
		// end of the enclosing group, reopened after each | of it
		var Scope = { S: false, X: false, M: false, Close: 0, Reopen: "" };
		var Stack = [];

		function Code() { return Pos < Len ? Src.charCodeAt(Pos) : -1; }
		function Next() { var C = Src.codePointAt(Pos); Pos += C > 0xFFFF ? 2 : 1; return C; }
		function IsSpace(C) { return C === 32 || (C >= 9 && C <= 13) || C === 0x85 || C === 0x2028 || C === 0x2029; }
		function SkipFree(InSet) {
			while (Scope.X && Pos < Len) {
				var C = Code();
				if (IsSpace(C)) { ++Pos; }
				else if (C === 35 && !InSet) { while (Pos < Len && Code() !== 10 && Code() !== 13) { ++Pos; } }
				else { break; }
			}
		}
		function Push(Start) { Stack.push(Scope); Scope = { S: Scope.S, X: Scope.X, M: Scope.M, Close: 0, Reopen: "", Start: Start, Atomic: -1 }; }
		function NewGroup(Name, User) { Slots.push({ Name: Name, User: User }); return OPEN + (Slots.length - 1) + END; }
		// An atomic group: RegExp has none, but a lookahead does not backtrack into its match, which a back reference then takes
		function Atomic(Body) { var Id = Slots.length; return "(?:(?=" + NewGroup(null, 0) + Body + "))" + REF + Id + END + ")"; }
		function HexDigits(Max) {
			var V = 0, N = 0;
			while (N < Max && Pos < Len) { var D = parseInt(Src.charAt(Pos), 16); if (isNaN(D)) { break; } V = V * 16 + D; ++Pos; ++N; }
			if (N === 0) { Fail("bad hex escape"); }
			return { V: V, N: N };
		}
		function HexEscape(Kind) {
			var R;
			if (Kind === 120 && Code() === 123) {
				++Pos; R = HexDigits(8);
				if (Code() !== 125) { Fail("bad hex escape"); }
				++Pos;
			} else {
				var Need = Kind === 120 ? 2 : (Kind === 117 ? 4 : 8);
				R = HexDigits(Need);
				if (Kind !== 120 && R.N !== Need) { Fail("bad hex escape"); }
			}
			if (R.V > 0x10FFFF) { Fail("bad code point"); }
			return R.V;
		}
		// After a backslash: { Char }, { Set } (a set operand), { Atom } (outside sets only) or { Quote } (\Q...\E)
		function Escape(InSet) {
			if (Pos >= Len) { Fail("trailing backslash"); }
			var C = Next();
			switch (C) {
				case 100: return { Set: "\\\\p{Nd}" };
				case 68: return { Set: "\\\\P{Nd}" };
				case 119: return { Set: WC };
				case 87: return { Set: "[^" + W + "]" };
				case 115: return { Set: "[" + SP + "]" };
				case 83: return { Set: "[^" + SP + "]" };
				case 104: return { Set: "[\\\\t\\\\p{Zs}]" };
				case 72: return { Set: "[^\\\\t\\\\p{Zs}]" };
				case 118: return { Set: "[" + LT + "]" };
				case 86: return { Set: "[^" + LT + "]" };
				case 112: case 80: {
					var Name;
					if (Code() === 123) {
						var Close = Src.indexOf("}", Pos);
						if (Close < 0) { Fail("bad property"); }
						Name = Src.substring(Pos + 1, Close); Pos = Close + 1;
					} else {
						if (Pos >= Len) { Fail("bad property"); }
						Name = String.fromCodePoint(Next());
					}
					var Neg = C === 80;
					if (Name.charAt(0) === "^") { Neg = !Neg; Name = Name.substring(1); }
					return { Set: Property(Name, Neg) };
				}
				case 110: return { Char: 10 };
				case 114: return { Char: 13 };
				case 116: return { Char: 9 };
				case 102: return { Char: 12 };
				case 97: return { Char: 7 };
				case 101: return { Char: 27 };
				case 99: if (Pos >= Len) { Fail("bad control escape"); } return { Char: Next() & 31 };
				case 120: case 117: case 85: return { Char: HexEscape(C) };
				case 48: {
					var V = 0, N = 0;
					while (N < 3 && Pos < Len) { var D = Code() - 48; if (D < 0 || D > 7 || V * 8 + D > 255) { break; } V = V * 8 + D; ++Pos; ++N; }
					if (N === 0) { Fail("bad octal escape"); }
					return { Char: V };
				}
				case 81: {
					var End = Src.indexOf("\\\\E", Pos);
					var Quoted = Src.substring(Pos, End < 0 ? Len : End);
					Pos = End < 0 ? Len : End + 2;
					return { Quote: Quoted };
				}
				case 69: return { Quote: "" };
				case 78: Fail("named characters are not supported");
			}
			if (InSet) {
				if (C === 98) { return { Char: 8 }; }
			} else {
				switch (C) {
					case 98: return { Atom: "(?:(?<=" + WC + ")(?!" + WC + ")|(?<!" + WC + ")(?=" + WC + "))" };
					case 66: return { Atom: "(?:(?<=" + WC + ")(?=" + WC + ")|(?<!" + WC + ")(?!" + WC + "))" };
					case 65: return { Atom: "(?<![\\\\s\\\\S])" };
					case 122: return { Atom: "(?![\\\\s\\\\S])" };
					case 90: return { Atom: EndBeforeTerminator };
					case 82: return { Atom: "(?:\\\\r\\\\n|\\\\r(?!\\\\n)|[\\\\n\\\\x0B\\\\f\\\\u0085\\\\u2028\\\\u2029])" };
					case 88: return { Atom: Atomic(Grapheme) };
					case 107: {
						var Gt = Src.indexOf(">", Pos);
						if (Code() !== 60 || Gt < 0) { Fail("bad named back reference"); }
						var Ref = Src.substring(Pos + 1, Gt); Pos = Gt + 1;
						return { Atom: "\\\\k<" + Ref + ">" };
					}
				}
				if (C >= 49 && C <= 57) {
					// A back reference takes as many digits as still name a group of the pattern
					var G = C - 48;
					while (Pos < Len) { var D2 = Code() - 48; if (D2 < 0 || D2 > 9 || G * 10 + D2 > TotalGroups) { break; } G = G * 10 + D2; ++Pos; }
					return { Atom: "(?:" + REF + "u" + G + END + ")" };
				}
			}
			// Other escaped letters are literals (ICU's default; UREGEX_ERROR_ON_UNKNOWN_ESCAPES is off)
			if (C >= 48 && C <= 57) { Fail("bad escape"); }
			return { Char: C };
		}
		function Quantifier() {
			SkipFree(false);
			var C = Code();
			if (C === 42 || C === 43 || C === 63) {
				Out += Src.charAt(Pos); ++Pos;
			} else if (C === 123) {
				var Close = Src.indexOf("}", Pos);
				var Body = Close < 0 ? "" : Src.substring(Pos + 1, Close);
				var Comma = Body.indexOf(",");
				var Lo = Comma < 0 ? Body : Body.substring(0, Comma), Hi = Comma < 0 ? "0" : (Body.substring(Comma + 1) || "0");
				if (!IsDigits(Lo) || !IsDigits(Hi)) { Fail("bad interval"); }
				Out += "{" + Body + "}"; Pos = Close + 1;
			} else {
				return;
			}
			C = Code();
			if (C === 63) { Out += "?"; ++Pos; }
			else if (C === 43) { ++Pos; Out = Out.substring(0, AtomStart) + Atomic(Out.substring(AtomStart)); }
		}
		// A set, after its "["; RegExp v-mode syntax, nested sets and && -- as ICU's
		function ParseSet() {
			var Neg = false;
			if (Code() === 94) { Neg = true; ++Pos; }
			var Operands = [], Ops = [], Items = [], First = true;
			function Single(Lo) {
				if (Code() === 45 && Pos + 1 < Len && Src.charCodeAt(Pos + 1) !== 93 && Src.charCodeAt(Pos + 1) !== 45 && Src.charCodeAt(Pos + 1) !== 91) {
					++Pos;
					var Hi;
					if (Code() === 92) { ++Pos; var E = Escape(true); if (E.Char === undefined) { Fail("bad range"); } Hi = E.Char; }
					else { Hi = Next(); }
					if (Hi < Lo) { Fail("bad range"); }
					Items.push(Lit(Lo) + "-" + Lit(Hi));
				} else {
					Items.push(Lit(Lo));
				}
			}
			for (;;) {
				SkipFree(true);
				if (Pos >= Len) { Fail("unclosed set"); }
				var C = Code(), C2 = Pos + 1 < Len ? Src.charCodeAt(Pos + 1) : -1;
				if (C === 93 && !First) { ++Pos; break; }
				First = false;
				if ((C === 38 && C2 === 38) || (C === 45 && C2 === 45)) {
					Operands.push(Items); Ops.push(C === 38 ? "&&" : "--"); Items = []; Pos += 2; continue;
				}
				if ((C === 38 || C === 45) && C2 === 91 && Items.length) {
					Operands.push(Items); Ops.push(C === 38 ? "&&" : "--"); Items = []; ++Pos; continue;
				}
				if (C === 91) {
					if (C2 === 58) {
						var End = Src.indexOf(":]", Pos + 2);
						if (End < 0) { Fail("bad POSIX class"); }
						var Name = Src.substring(Pos + 2, End), NegP = Name.charAt(0) === "^";
						if (NegP) { Name = Name.substring(1); }
						var PosixSet = Posix[Name.toLowerCase()];
						if (PosixSet === undefined) { Fail("unknown POSIX class"); }
						Items.push(NegP ? "[^" + PosixSet + "]" : PosixSet); Pos = End + 2;
					} else {
						++Pos; Items.push(ParseSet());
					}
					continue;
				}
				if (C === 92) {
					++Pos;
					var Esc = Escape(true);
					if (Esc.Quote !== undefined) { for (var Q = 0; Q < Esc.Quote.length;) { var QC = Esc.Quote.codePointAt(Q); Q += QC > 0xFFFF ? 2 : 1; Items.push(Lit(QC)); } }
					else if (Esc.Set !== undefined) { Items.push(Esc.Set); }
					else { Single(Esc.Char); }
					continue;
				}
				Single(Next());
			}
			Operands.push(Items);
			for (var K = 0; K < Operands.length; ++K) { if (!Operands[K].length) { Fail("empty set"); } }
			if (!Ops.length) { return "[" + (Neg ? "^" : "") + Operands[0].join("") + "]"; }
			// RegExp takes one kind of operator per set: fold left, as ICU evaluates
			var Acc = "[" + Operands[0].join("") + "]";
			for (var O = 0; O < Ops.length; ++O) { Acc = "[" + Acc + Ops[O] + "[" + Operands[O + 1].join("") + "]]"; }
			return Neg ? "[^" + Acc + "]" : Acc;
		}
		// "(?" flags: ismwx on, after "-" off
		function InlineFlags() {
			var On = "", Off = "", Minus = false;
			for (;;) {
				if (Pos >= Len) { Fail("unclosed group"); }
				var C = Src.charAt(Pos);
				if (C === "-") { if (Minus) { Fail("bad flags"); } Minus = true; ++Pos; continue; }
				if (C === "w") { Fail("the w flag is not supported"); }
				if ("ismx".indexOf(C) >= 0) { if (Minus) { Off += C; } else { On += C; } ++Pos; continue; }
				if (C === ")" || C === ":") { ++Pos; return { On: On, Off: Off, Scoped: C === ":" }; }
				Fail("bad flags");
			}
		}
		function Apply(Target, F) {
			if (F.On.indexOf("s") >= 0) { Target.S = true; } if (F.Off.indexOf("s") >= 0) { Target.S = false; }
			if (F.On.indexOf("x") >= 0) { Target.X = true; } if (F.Off.indexOf("x") >= 0) { Target.X = false; }
			if (F.On.indexOf("m") >= 0) { Target.M = true; } if (F.Off.indexOf("m") >= 0) { Target.M = false; }
		}
		function CaseModifier(F) {
			var I = F.On.indexOf("i") >= 0, NotI = F.Off.indexOf("i") >= 0;
			return (I || NotI) ? "(?" + (I ? "i" : "") + (NotI ? "-i" : "") + ":" : "";
		}
		function Group() {
			var Start = Out.length;
			if (Code() !== 63) { ++Groups; Out += NewGroup(null, Groups); Push(Start); return; }
			++Pos;
			var C = Code(), C2 = Pos + 1 < Len ? Src.charCodeAt(Pos + 1) : -1;
			if (C === 58 || C === 61 || C === 33) { Out += "(?" + Src.charAt(Pos); ++Pos; Push(Start); return; }
			if (C === 62) { var Id = Slots.length; Out += "(?:(?=" + NewGroup(null, 0); ++Pos; Push(Start); Scope.Atomic = Id; return; }
			if (C === 35) { var End = Src.indexOf(")", Pos); if (End < 0) { Fail("unclosed comment"); } Pos = End + 1; return; }
			if (C === 60 && (C2 === 61 || C2 === 33)) { Out += "(?<" + Src.charAt(Pos + 1); Pos += 2; Push(Start); return; }
			if (C === 60) {
				var Gt = Src.indexOf(">", Pos);
				if (Gt < 0) { Fail("bad group name"); }
				var Name = Src.substring(Pos + 1, Gt);
				++Groups; Names.push([Name, Groups]);
				Out += NewGroup(Name, Groups); Pos = Gt + 1; Push(Start); return;
			}
			var F = InlineFlags(), Mod = CaseModifier(F);
			if (F.Scoped) {
				Out += Mod || "(?:"; Push(Start); Apply(Scope, F); return;
			}
			Apply(Scope, F);
			if (!Mod) { return; }
			if (!Stack.length && !Out.length && !Scope.Close) {
				// At the start of the pattern: RegExp's own flag
				if (F.On.indexOf("i") >= 0) { if (Flags.indexOf("i") < 0) { Flags += "i"; } } else { Flags = Flags.replace("i", ""); }
				return;
			}
			Out += Mod; Scope.Close++; Scope.Reopen += Mod;
		}

		for (;;) {
			SkipFree(false);
			if (Pos >= Len) { break; }
			var C = Next();
			switch (C) {
				case 40: Group(); break;
				case 41:
					if (!Stack.length) { Fail("unmatched )"); }
					Out += ")".repeat(Scope.Close) + ")" + (Scope.Atomic >= 0 ? ")" + REF + Scope.Atomic + END + ")" : "");
					AtomStart = Scope.Start; Scope = Stack.pop(); Quantifier(); break;
				case 124: Out += ")".repeat(Scope.Close) + "|" + Scope.Reopen; break;
				case 91: AtomStart = Out.length; Out += ParseSet(); Quantifier(); break;
				case 46: AtomStart = Out.length; Out += Scope.S ? "[\\\\s\\\\S]" : "[^" + LT + "]"; Quantifier(); break;
				case 94: Out += Scope.M ? StartOfLine : "^"; break;
				case 36: Out += Scope.M ? EndOfLine : EndBeforeTerminator; break;
				case 42: case 43: case 63: case 123: Fail("nothing to repeat");
				case 92: {
					var E = Escape(false);
					if (E.Quote !== undefined) {
						for (var Q = 0; Q < E.Quote.length;) { var QC = E.Quote.codePointAt(Q); Q += QC > 0xFFFF ? 2 : 1; AtomStart = Out.length; Out += Lit(QC); }
						if (E.Quote.length) { Quantifier(); }
					} else {
						AtomStart = Out.length;
						Out += E.Atom !== undefined ? E.Atom : (E.Set !== undefined ? (E.Set.charAt(0) === "[" ? E.Set : "[" + E.Set + "]") : Lit(E.Char));
						Quantifier();
					}
					break;
				}
				default: AtomStart = Out.length; Out += Lit(C); Quantifier(); break;
			}
		}
		if (Stack.length) { Fail("unclosed group"); }
		Out += ")".repeat(Scope.Close);
		if (CountOnly) { return { Groups: Groups }; }
		var Number = [], Count = 0, UserMap = [0];
		for (var P = Out.indexOf(OPEN); P >= 0; P = Out.indexOf(OPEN, P + 1)) { Number[+Out.substring(P + 1, Out.indexOf(END, P))] = ++Count; }
		for (var K = 0; K < Slots.length; ++K) { if (Slots[K].User) { UserMap[Slots[K].User] = Number[K]; } }
		Out = Out.replace(Markers, function (Marker, Body) {
			if (Marker.charAt(0) === OPEN) { var Slot = Slots[+Body]; return Slot.Name !== null ? "(?<" + Slot.Name + ">" : "("; }
			var Target = Body.charAt(0) === "u" ? UserMap[+Body.substring(1)] : Number[+Body];
			if (!Target) { Fail("bad back reference"); }
			return "\\\\" + Target;
		});
		return { Source: Out, Flags: Flags, Groups: Groups, Names: Names, Map: UserMap };
	}

	function Str(Address, Length) {
		if (Length <= 0) { return ""; }
		var Units = new Uint16Array(HEAPU8.buffer, Address, Length), S = "";
		for (var I = 0; I < Length; I += 4096) { S += String.fromCharCode.apply(null, Units.subarray(I, Math.min(Length, I + 4096))); }
		return S;
	}
	function Entry(Source, Flags) {
		var Key = Flags + ":" + Source, E = Cache.get(Key);
		if (E) { return E; }
		E = { Re: null, Groups: -1, Names: [] };
		try {
			var CaseInsensitive = (Flags & 1) !== 0;
			var Counted = Translate(Source, CaseInsensitive, 1e9, true);
			var T = Translate(Source, CaseInsensitive, Counted.Groups, false);
			E.Re = new RegExp(T.Source, T.Flags); E.Groups = T.Groups; E.Names = T.Names; E.Map = T.Map;
		} catch (Err) {
			E.Re = null;
		}
		if (Cache.size >= 1024) { Cache.clear(); }
		Cache.set(Key, E);
		return E;
	}

	globalThis.__ueRegex = {
		Compile: function (Source, SourceLength, Flags) {
			var E = Entry(Str(Source, SourceLength), Flags);
			return E.Re ? E.Groups : -1;
		},
		Find: function (Source, SourceLength, Flags, Id, Input, InputLength, Begin, End, From, Out, OutCount) {
			var E = Entry(Str(Source, SourceLength), Flags);
			if (!E.Re) { return -2; }
			if (TextId !== Id) { TextId = Id; Text = Str(Input, InputLength); SliceBegin = -1; }
			if (SliceBegin !== Begin || SliceEnd !== End) { SliceBegin = Begin; SliceEnd = End; Slice = Text.substring(Begin, End); }
			E.Re.lastIndex = From - Begin;
			var M = E.Re.exec(Slice);
			if (!M) { return -1; }
			var Indices = M["indices"], Offsets = new Int32Array(HEAPU8.buffer, Out, OutCount);
			for (var G = 0; G * 2 + 1 < OutCount; ++G) {
				var R = Indices[G ? E.Map[G] : 0];
				Offsets[G * 2] = R ? R[0] + Begin : -1;
				Offsets[G * 2 + 1] = R ? R[1] + Begin : -1;
			}
			return E.Groups;
		},
		GroupIndex: function (Source, SourceLength, Flags, Name, NameLength) {
			var E = Entry(Str(Source, SourceLength), Flags), Wanted = Str(Name, NameLength);
			for (var I = 0; I < E.Names.length; ++I) { if (E.Names[I][0] === Wanted) { return E.Names[I][1]; } }
			return -1;
		}
	};
});

// The capture group count, or -1 when the pattern is not valid
EM_JS(int, WasmRegex_Compile, (double Source, int SourceLength, int Flags), {
	return globalThis.__ueRegex.Compile(Source, SourceLength, Flags);
});

// The next match at or after From inside [Begin, End): fills Out with (begin, end) per group and returns the group count; -1
// when there is none, -2 when the pattern is not valid. TextId names the input, which the thread keeps decoded between calls
EM_JS(int, WasmRegex_Find, (double Source, int SourceLength, int Flags, double TextId, double Input, int InputLength, int Begin, int End, int From, double Out, int OutCount), {
	return globalThis.__ueRegex.Find(Source, SourceLength, Flags, TextId, Input, InputLength, Begin, End, From, Out, OutCount);
});

// The number of the named capture group, or -1
EM_JS(int, WasmRegex_GroupIndex, (double Source, int SourceLength, int Flags, double Name, int NameLength), {
	return globalThis.__ueRegex.GroupIndex(Source, SourceLength, Flags, Name, NameLength);
});

namespace UE::Wasm::Regex::Private
{
	// Addresses go to JavaScript as doubles (exact below 2^53), not as wasm64 BigInt pointers
	double Address(const void* Pointer)
	{
		return static_cast<double>(reinterpret_cast<UPTRINT>(Pointer));
	}

	void Install()
	{
		thread_local bool bInstalled = false;
		if (!bInstalled)
		{
			WasmRegex_Install();
			bInstalled = true;
		}
	}

	/** Names each matcher's input for the per-thread decoded copy */
	std::atomic<uint64> NextTextId{1};

	bool IsSurrogatePair(const FString& String, int32 Index)
	{
		return Index + 1 < String.Len() && StringConv::IsHighSurrogate(String[Index]) && StringConv::IsLowSurrogate(String[Index + 1]);
	}
}

class FRegexPatternImplementation
{
public:
	FRegexPatternImplementation(const FString& InSource, ERegexPatternFlags InFlags)
		: Source(InSource)
		, Flags(EnumHasAnyFlags(InFlags, ERegexPatternFlags::CaseInsensitive) ? 1 : 0)
	{
		UE::Wasm::Regex::Private::Install();
		GroupCount = WasmRegex_Compile(UE::Wasm::Regex::Private::Address(*Source), Source.Len(), Flags);
	}

	FString Source;
	int32 Flags = 0;
	/** -1 when the pattern is not valid */
	int32 GroupCount = -1;
};

FRegexPattern::FRegexPattern(const FString& SourceString, ERegexPatternFlags Flags /*= ERegexPatternFlags::None*/)
	: Implementation(MakeShared<FRegexPatternImplementation>(SourceString, Flags))
{
}

bool FRegexPattern::IsValid() const
{
	return Implementation->GroupCount >= 0;
}

/** Follows ICU's RegexMatcher: find() goes on after the previous match (one code point further after an empty one) and keeps
failing after a failed find until a reset; region() and the replace functions reset; replacing resets the region as well. */
class FRegexMatcherImplementation
{
public:
	FRegexMatcherImplementation(const FRegexPatternImplementation& Pattern, const FString& InInput)
		: Source(Pattern.Source)
		, Flags(Pattern.Flags)
		, GroupCount(Pattern.GroupCount)
		, Input(InInput)
		, TextId(UE::Wasm::Regex::Private::NextTextId.fetch_add(1, std::memory_order_relaxed))
		, RegionEnd(InInput.Len())
	{
		if (IsValid())
		{
			Offsets.Init(INDEX_NONE, (GroupCount + 1) * 2);
		}
	}

	bool IsValid() const
	{
		return GroupCount >= 0;
	}

	void Reset()
	{
		SearchFrom = RegionBegin;
		bMatched = false;
		bFailed = false;
	}

	bool Find()
	{
		using namespace UE::Wasm::Regex::Private;
		if (!IsValid() || bFailed)
		{
			return false;
		}
		int32 From = SearchFrom;
		if (bMatched && Offsets[0] == Offsets[1])
		{
			if (From >= RegionEnd)
			{
				bMatched = false;
				bFailed = true;
				return false;
			}
			From += IsSurrogatePair(Input, From) ? 2 : 1;
		}
		Install();
		const int32 Result = WasmRegex_Find(Address(*Source), Source.Len(), Flags, static_cast<double>(TextId), Address(*Input), Input.Len(),
			RegionBegin, RegionEnd, From, Address(Offsets.GetData()), Offsets.Num());
		if (Result < 0)
		{
			bMatched = false;
			bFailed = true;
			return false;
		}
		bMatched = true;
		SearchFrom = Offsets[1];
		return true;
	}

	int32 GroupBegin(int32 Index) const
	{
		return (bMatched && Index >= 0 && Index <= GroupCount) ? Offsets[Index * 2] : INDEX_NONE;
	}

	int32 GroupEnd(int32 Index) const
	{
		return (bMatched && Index >= 0 && Index <= GroupCount) ? Offsets[Index * 2 + 1] : INDEX_NONE;
	}

	void AppendGroup(FString& Result, int32 Index) const
	{
		const int32 Begin = GroupBegin(Index);
		const int32 End = GroupEnd(Index);
		if (Begin >= 0 && End >= Begin)
		{
			Result.AppendChars(*Input + Begin, End - Begin);
		}
	}

	/** ICU's replacement syntax: $n (digits while they still name a group; a first digit past the group count adds nothing), ${name}, and \ quoting the next character
	(\uhhhh and \Uhhhhhhhh as code points) */
	void AppendReplacement(FString& Result, FStringView Replacement) const
	{
		const int32 Length = Replacement.Len();
		for (int32 Index = 0; Index < Length; ++Index)
		{
			const TCHAR Char = Replacement[Index];
			if (Char == TEXT('\\'))
			{
				if (Index + 1 >= Length)
				{
					break;
				}
				const TCHAR Escaped = Replacement[++Index];
				const int32 HexDigits = Escaped == TEXT('u') ? 4 : (Escaped == TEXT('U') ? 8 : 0);
				uint32 CodePoint = 0;
				int32 Digit = 0;
				for (; HexDigits && Digit < HexDigits && Index + 1 + Digit < Length && FChar::IsHexDigit(Replacement[Index + 1 + Digit]); ++Digit)
				{
					CodePoint = CodePoint * 16 + FParse::HexDigit(Replacement[Index + 1 + Digit]);
				}
				if (HexDigits && Digit == HexDigits && CodePoint <= 0x10FFFF)
				{
					Index += HexDigits;
					if (CodePoint > 0xFFFF)
					{
						Result.AppendChar(static_cast<TCHAR>(0xD800 + ((CodePoint - 0x10000) >> 10)));
						Result.AppendChar(static_cast<TCHAR>(0xDC00 + ((CodePoint - 0x10000) & 0x3FF)));
					}
					else
					{
						Result.AppendChar(static_cast<TCHAR>(CodePoint));
					}
				}
				else
				{
					Result.AppendChar(Escaped);
				}
				continue;
			}
			if (Char != TEXT('$') || Index + 1 >= Length)
			{
				Result.AppendChar(Char);
				continue;
			}
			if (Replacement[Index + 1] == TEXT('{'))
			{
				int32 Close = Index + 2;
				while (Close < Length && Replacement[Close] != TEXT('}'))
				{
					++Close;
				}
				if (Close < Length)
				{
					UE::Wasm::Regex::Private::Install();
					const FStringView Name = Replacement.Mid(Index + 2, Close - Index - 2);
					const int32 Group = WasmRegex_GroupIndex(UE::Wasm::Regex::Private::Address(*Source), Source.Len(), Flags,
						UE::Wasm::Regex::Private::Address(Name.GetData()), Name.Len());
					AppendGroup(Result, Group);
					Index = Close;
					continue;
				}
				Result.AppendChar(Char);
				continue;
			}
			int32 Group = 0;
			int32 Digits = 0;
			while (Index + 1 < Length && FChar::IsDigit(Replacement[Index + 1]))
			{
				const int32 Longer = Group * 10 + (Replacement[Index + 1] - TEXT('0'));
				if (Digits > 0 && Longer > GroupCount)
				{
					break;
				}
				Group = Longer;
				++Index;
				++Digits;
			}
			if (Digits == 0)
			{
				Result.AppendChar(Char);
				continue;
			}
			AppendGroup(Result, Group);
		}
	}

	FString Replace(FStringView Replacement, bool bAll)
	{
		RegionBegin = 0;
		RegionEnd = Input.Len();
		Reset();
		FString Result;
		int32 Copied = 0;
		while (Find())
		{
			Result.AppendChars(*Input + Copied, Offsets[0] - Copied);
			AppendReplacement(Result, Replacement);
			Copied = Offsets[1];
			if (!bAll)
			{
				break;
			}
		}
		Result.AppendChars(*Input + Copied, Input.Len() - Copied);
		return Result;
	}

	FString Source;
	int32 Flags = 0;
	int32 GroupCount = -1;
	FString Input;
	uint64 TextId = 0;
	int32 RegionBegin = 0;
	int32 RegionEnd = 0;
	int32 SearchFrom = 0;
	bool bMatched = false;
	bool bFailed = false;
	/** (begin, end) of the match and of each capture group; INDEX_NONE for a group that took no part */
	TArray<int32> Offsets;
};

FRegexMatcher::FRegexMatcher(const FRegexPattern& SourcePattern, const FString& InputString)
	: Pattern(SourcePattern)
	, Implementation(MakeShared<FRegexMatcherImplementation>(Pattern.Implementation.Get(), InputString))
{
}

FRegexMatcher::FRegexMatcher(FRegexPattern&& SourcePattern, const FString& InputString)
	: Pattern(MoveTemp(SourcePattern))
	, Implementation(MakeShared<FRegexMatcherImplementation>(Pattern.Implementation.Get(), InputString))
{
}

bool FRegexMatcher::IsValid() const
{
	return Implementation->IsValid();
}

bool FRegexMatcher::FindNext()
{
	return Implementation->Find();
}

FString FRegexMatcher::ReplaceFirst(FStringView Replacement)
{
	return Implementation->IsValid() ? Implementation->Replace(Replacement, false) : FString(Replacement);
}

FString FRegexMatcher::ReplaceAll(FStringView Replacement)
{
	return Implementation->IsValid() ? Implementation->Replace(Replacement, true) : FString(Replacement);
}

int32 FRegexMatcher::GetMatchBeginning()
{
	return Implementation->GroupBegin(0);
}

int32 FRegexMatcher::GetMatchEnding()
{
	return Implementation->GroupEnd(0);
}

int32 FRegexMatcher::GetCaptureGroupBeginning(const int32 Index)
{
	return Implementation->GroupBegin(Index);
}

int32 FRegexMatcher::GetCaptureGroupEnding(const int32 Index)
{
	return Implementation->GroupEnd(Index);
}

FString FRegexMatcher::GetCaptureGroup(const int32 Index)
{
	const int32 Begin = FMath::Max(0, Implementation->GroupBegin(Index));
	const int32 End = FMath::Max(Begin, Implementation->GroupEnd(Index));
	return Implementation->Input.Mid(Begin, End - Begin);
}

int32 FRegexMatcher::GetBeginLimit()
{
	return Implementation->IsValid() ? Implementation->RegionBegin : INDEX_NONE;
}

int32 FRegexMatcher::GetEndLimit()
{
	return Implementation->IsValid() ? Implementation->RegionEnd : INDEX_NONE;
}

void FRegexMatcher::SetLimits(const int32 BeginIndex, const int32 EndIndex)
{
	FRegexMatcherImplementation& Matcher = Implementation.Get();
	if (Matcher.IsValid() && BeginIndex >= 0 && BeginIndex <= EndIndex && EndIndex <= Matcher.Input.Len())
	{
		Matcher.RegionBegin = BeginIndex;
		Matcher.RegionEnd = EndIndex;
		Matcher.Reset();
	}
}
#endif
