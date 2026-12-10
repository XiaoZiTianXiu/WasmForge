// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslDocs.h"

namespace UE::GraphDsl::BlueprintDsl
{
	// Split to stay below MSVC's 16 KiB string-literal limit.
	const FString& UsageDocs()
	{
		static const FString Docs =
			TEXT(R"BPDSL(BLUEPRINT DIALECT

Blueprint graphs combine statement exec flow with data expressions. Preserve graph-owned names
exactly as Read returns them.

Level Blueprints are supported while their map is open in the editor; actor literals and
actor-bound events are not. A Level Blueprint's path is
`<MapPath>.<MapName>:PersistentLevel.<MapName>`, for example
`/Game/Maps/Arena.Arena:PersistentLevel.Arena`.

NODE NAMES

Function and variable call heads are references (`Owner.Member`, or `self.Member` for this
Blueprint's class chain). A few built-in forms use `|` (`|MakeArray`, `Timeline|Name`,
`AddComponent|Name`, `Collapsed|Name`, and entry families such as `Key|F5`). BlueprintToolset's
GetNodeTypePins takes the same references. Palette ids (`Category|Name`, for example
`Development|PrintString`) are not call heads. Use FindNodeReferences to look a reference up, and
Schema to see its pins.

ENTRIES

    (event `EventName` [(params ...)] stmt ...)
    (fn `FunctionName` [(params ...)] stmt ...)

An actor Blueprint's construction script is its function `UserConstructionScript`:

    (fn `UserConstructionScript` stmt ...)

An engine or interface override uses the implemented member reference:

    (event `self.ReceiveBeginPlay` ...)
    (event `SomeInterface.OnThing` ...)

A component-bound event uses `self.Component.Dispatcher`:

    (event `self.MeshComp.OnComponentHit` ...)

Custom events use a bare graph-owned name. Preserve an emitted `Custom|` prefix.

The disabled placeholder events the editor places in a new Blueprint (such as BeginPlay, Tick, and
ActorBeginOverlap) do not read. Writing the event they stand for takes the placeholder over: it is
enabled, or takes the state its `:!enabledstate` spells, and its placeholder note is cleared. A
write that leaves a placeholder out keeps it.

A handler whose own name differs from the function or event dispatcher supplying its parameters
uses `:!signature`:

    (event `HandleDied`
      :!signature `self.OnDied`
      (params (Damage))
      stmt ...)

    (event `GameplayCue.Bumper.Knock`
      :!signature `GameplayCueInterface.BlueprintCustomHandler`
      (params (EventType) (Parameters))
      stmt ...)

SIGNATURES

    (fn `Score`
      (params (Name :type TypeId :default Value) ...)
      (returns (Name :type TypeId) ...)
      (locals (Name :type TypeId :default Value) ...)
      stmt ...)

The sections follow the entry name and configuration keywords, each at most once and in this order.
`(returns ...)` declares a function's outputs and `(locals ...)` its local variables; neither fits
an `(event ...)`. A section that is present is the exact set: listed items are added or updated,
and unlisted ones are removed, so `(params)` removes every parameter. An absent section leaves
that part alone. A new item needs `:type`; a listed one is retyped when its `:type` names another
type, and its `:default` is set when it differs. The order of the section is the order of the
pins. Items match by name, so a renamed item is a removal plus an addition. A function's first
output adds its result node. `(fn ...)` still needs an existing function graph.

A signature the entry inherits stays read-only: an override, an interface function, a handler
with `:!signature`, or an event bound to a dispatcher. Its sections describe the live pins, a name
the entry lacks fails, and a mismatched `:type` or `:default` warns while the graph wins. Locals
are always the function's own.

A pin type is spelled as the editor words it, except that a class, struct, or enum is named the way
type references name it, followed by its kind: `Integer`, `Pawn Object Reference`,
`Vector Structure`, `/Game/Modes/E_Mode Enum`, `Array of Actor Object Reference`.

INPUT EVENTS

Input event names encode their family and identity:

    `Key|F5`
    `Key|Ctrl+Shift+F5`                   modifiers are part of the key's identity
    `InputAction|Fire`
    `InputAxis|MoveForward`
    `InputAxisKey|Gamepad_LeftX`
    `InputVectorAxis|Mouse2D`
    `InputTouch`
    `EnhancedInput|/Game/Input/IA_Move`   enhanced input action path

Each family names only what the editor's palette offers: `Key|` takes digital keys,
`InputAxisKey|` 1D axes, and `InputVectorAxis|` 2D and 3D axes, all bindable in Blueprints.
`InputAction|` and `InputAxis|` take mapping names from Project Settings > Input, and
`EnhancedInput|` an action asset in a mounted content folder. Two events of one key that differ in
modifiers are two events.

Events with several exec outputs use named sections before any trailing statements; trailing
statements join the sections' dangling ends:

    (event `Key|F5` :consume false
      (params (Key))
      (:`Pressed` (`KismetSystemLibrary.PrintString` "down"))
      (:`Released` (`KismetSystemLibrary.PrintString` "up")))

Configuration keywords are emitted only when non-default: `:consume`, `:paused`, and
`:overrideparent`. Omitted keys reset to defaults.

A function entry takes `:threadsafe true` to make the function thread-safe:

    (fn `Score` :threadsafe true
      (params (Value :type Integer)) ...)

Read prints it only on a thread-safe function, and a write that omits it clears it.

STATEMENTS

    (set `self.Member` value)
    (set `Owner.Member` target value)
    (add `self.Dispatcher` handler)
    (remove `self.Dispatcher` handler)
    (clear `self.Dispatcher`)
    (message `Interface.Function` target args...)
    (cast `Class` object (:`then` ...) (:`CastFailed` ...))
    (castclass `Class` class-value (:`then` ...) (:`CastFailed` ...))
    (setmembers `Struct` :`StructRef` target :`Member` value ...)
    (return [value ...])
    (if condition stmt ... [(elif condition stmt ...) | (else stmt ...)])
    (for item (range stop) stmt ...)
    (for item (range start stop) stmt ...)
    (for item array stmt ...)
    (for (item index) array stmt ...)
    (while condition stmt ...)
    (switch `Type` value (:`Case` stmt ...) ...)
    (break)
    (goto label)

`setmembers` changes only named members. `message` is a runtime-checked interface call; a plain
member call is direct. `elif` or `else` must end its enclosing branch. `break` exits the innermost
`for` loop; a `while` has no break, so `(break)` directly in one is refused. A call that has exec
outputs but no value, such as an IsValid macro, is a statement and is refused where a value is read.
`(return value ...)` needs a graph with outputs. Range stops are exclusive.

`_` is a no-op statement. As an argument it leaves that pin unchanged, including an unspellable
struct default or by-reference parameter.

MULTI-EXEC CALLS

    (`NodeType` args...
      (:`ExecOut1` stmt ...)
      (:`ExecOut2` stmt ...))

Named exec sections follow data arguments. Trailing statements run after the continuations rejoin.
``(:`Pin`)`` leaves an output unwired; ``(:`Pin` _)`` connects it to the trailing statement.
A MultiGate fires one of its outputs per arrival; each output is a section:

    (`|MultiGate` :`Loop` true
      (:`Out 0` (`KismetSystemLibrary.PrintString` "first"))
      (:`Out 1` (`KismetSystemLibrary.PrintString` "second")))

Continuation bodies expose each data output as an implicit local: lowercase the pin name, replace
spaces with underscores, and prefix `_` (`Return Value` becomes `_return_value`). Bind the call to
use an output afterward. Bindings remain visible to later continuations and trailing statements.
A bind holds for the rest of its entry, past the `if` branch, `switch` case, or continuation that
makes it, so a name binds once per entry: give each branch its own name. A loop body's bindings end
with the loop.

MULTIPLE DATA OUTPUTS

An inline pure call selects its first data output. To select others, bind names to outputs in order:

    (bind (value found) (`BlueprintMapLibrary.Find` map key))

Use throwaway names for preceding outputs.
)BPDSL")
			TEXT(R"BPDSL(
SEVERAL SOURCES ON ONE PIN

A call's target pin can take several objects, and the call runs once for each.
``(links source ...)`` lists them, two or more, in link order; Read prints every source of such a
pin this way:

    (`Actor.K2_DestroyActor` (links (`self.DslFirst`) (`self.DslSecond`)))

Each source is a wired value: a bound name, a call, or `(stale ...)`. Every other input pin holds
one link, so a write refuses `(links ...)` there.

ANCHORED NODES

Timelines, add-component calls and collapsed nodes address existing nodes; a missing match is an
error and omission does not delete one. An anchored call owns the node's wiring; omitted keywords
preserve live pin values. BlueprintToolset's AddTimeline creates a timeline.

To delete an anchored node, write its statement as ``(`Timeline|Name` :!delete)``,
``(`AddComponent|TemplateName` :!delete)`` or ``(`Collapsed|Name` :!delete)``, with nothing else in
it, directly in an entry's body or one of its section bodies (such as ``(:`Pressed` ...)`` under an
input key event), never inside a control-flow body or a value. A delete names only a node its own
entry reaches: one that only another entry reaches is refused, naming that entry, while a node no
entry reaches may be deleted from any entry, and one this entry shares with another is its own to
delete. Deleting a timeline also removes its template, and deleting a collapsed node removes its
graph. The statement takes no place in the flow: what ran before it runs on into what follows, and
what the node ran goes with it unless another statement keeps it. Each delete of an add-component
template removes one of its nodes. Deleting a node that is already gone warns and changes nothing. A
document cannot both delete a node and write a statement for it, nor delete a collapsed node and
write its graph's entry. Only anchored statements take `:!delete`; leave any other statement out to
delete its node.

A timeline is one ``(`Timeline|Name` ...)`` statement with input keywords, output binds, and
continuations. It enters `Play` unless ``:!via `Pin` `` names another exec input. Other arrivals use
a goto to its label with the same `:!via`. Query Schema for available pins.

    (bind (_direction _fader) (`Timeline|FadeTimeline` :!via `PlayFromStart` :!label _fade)
      (:`Update` (`KismetMaterialLibrary.SetScalarParameterValue`
        :`ParameterName` "Fade" :`ParameterValue` _fader)))
    ...
    (goto _fade :!via `Reverse`)

A ``(tracks ...)`` section right after the timeline head sets its length and its float and event
tracks. A float track lists ``(time value)`` keys, an event track the times it fires. A float track
is a data output and an event track an exec output, both named after the track. The section is the
exact set of float and event tracks: listed tracks are added or take the listed keys, unlisted ones
are removed. Vector and color tracks are not spelled and are kept. A timeline without the section
keeps its tracks. ``:length`` is a number of seconds above 0.0001, which the timeline then plays to,
or ``last-keyframe`` to end it at its last key. Read prints the section for a timeline with tracks,
a length other than 5, or a length set by its last keyframe.

    (`Timeline|Fade`
      (tracks :length 2.0
        (float `Alpha` (0.0 0.0) (2.0 1.0))
        (event `Halfway` 1.0))
      (:`Halfway` (`KismetSystemLibrary.PrintString` "half")))

``(`AddComponent|TemplateName` ...)`` addresses an existing add-component node. Each occurrence
claims one matching node.
)BPDSL")
			TEXT(R"BPDSL(
EXPRESSIONS

    variable      Name
    arithmetic    (+ a b ...) (- a b ...) (* a b ...) (/ a b ...) (mod a b) (- value)
    comparison    (== a b) (!= a b) (< a b) (<= a b) (> a b) (>= a b)
                  (== a b :`ErrorTolerance` 0.01) names an input past the operands
    boolean       (and a b ...) (or a b ...) (xor a b) (not value)
    conditional   (select `Type` value :`Case` result ...)
Numeric literals preserve pin type: a real pin reads `0.0`, while an integer pin reads `0`. An
operator resolves from wired operands first, then Float or Bool literals. An Int literal uses the
width selected by other operands, or `int` when none selects one. `==` and `!=` on strings and text
ignore case; a string literal makes a string comparison when no other operand has a type. An exact
comparison calls `KismetStringLibrary.EqualEqual_StrStr` or `KismetTextLibrary.EqualEqual_TextText`.

Every bare non-literal atom is a local reference. Quote identifier-like values such as class paths,
enum values, and asset paths:

    "/Script/Engine.StaticMeshActor"
    "AlwaysSpawn"
    "/Game/Meshes/SM_Cube.SM_Cube"

Use `null` to clear an object, class, soft, or interface reference. The bare local `self` is the
owning Blueprint object; a parameter named `self` shadows it.

A plain string on a text pin writes new localizable text. ``(loctable "TableId" "Key")`` names a
string table entry instead, and a pin holding one reads back that way. It is valid only on a text
pin passed by value, and it spells Text where literals type a Select or Make container.

COMPONENT AND OUTPUT ACCESS

These fixed attributes lower to Break nodes:

    .x .y .z                    vector
    .pitch .yaw .roll           rotator
    .location .rotation .scale  transform

Any other `.Name` selects that output pin without creating a node. Reads use it for statement
outputs and visible optional members; pure calls use a multi-output bind instead.

STRUCT VALUES

Vector-family defaults use positional tuples; other structs use ``(struct :`Field` value ...)`` with
default-valued fields omitted:

    (1 2 3)
    (struct :`Yaw` 90)
    (struct :`Min` (1 2 3))

A Rotator uses `Pitch`, `Yaw`, and `Roll`; colors use their named channels. A struct value on a
by-reference pin splits and fills that pin. An incompatible struct form fails the write.

MEMBERS AND NODE TYPES

Members use `Owner.Member`. `self` means this Blueprint's class chain; another owner is a native
class name or Blueprint class path. Every member is spelled by its authored name, as Read prints it:
`K2_SetActorLocation`, not `SetActorLocation`. A variable of this Blueprint's own class chain that a
node reaches through a target pin is spelled with its class instead of `self`.

    (`self.UpdateScore` 5)
    (set `self.Health` 100)
    (`Actor.SetActorHiddenInGame` target true)
    (`/Game/Doors/BP_Door.Open` door)

Member references resolve on the named class, not through the palette. Function-local variables and
parameters use `local.Name` inside their function; only variables are writable. A function declares
its local variables in its `(locals (Name :type TypeId :default Value) ...)` section.

`parent.Function` calls the nearest parent class's implementation, as Super::Function does in C++:

    (`parent.ReceiveBeginPlay`)

Macros use their library asset or `self` as owner:

    (`/Engine/EditorBlueprintResources/StandardMacros.Gate`)
    (`self.MyMacro`)

Struct operations use a native struct name or struct asset path:

    (make `Margin` 1.0 2.0)
    (bind (_min _max) (break `Box` box))
    (setmembers `Margin` :`StructRef` target :`Top` 2.0)
)BPDSL")
			TEXT(R"BPDSL(
A user-defined struct's members are named as the struct's editor shows them.

Class casts use the target class. Without `:!pure`, a cast is the exec cast: a bind takes the typed
value, statements after it run only on success, and a failed cast ends the flow unless a
``(:`CastFailed` ...)`` continuation handles it. `:!pure true` selects the pure cast, which has no
exec pins: a two-name bind takes value and success, and `bSuccess` may be selected. Casting an enum
reference is the byte-to-enum cast, which is always pure.

    (bind _pawn (cast `Pawn` object))
    (cast `Pawn` object (:`CastFailed` ...))
    (bind (_pawn _ok) (cast `Pawn` object :!pure true))
    (bind _reason (cast `EEndPlayReason` byte))

A call to a pure function that has an output takes `:!pure false` to show its exec pins: it runs
where it stands in the flow, once, and binds its outputs as an impure call does. Read prints
`:!pure` on a call only when its form differs from its function's, and a write that omits it gives
the call its function's form.

    (bind _roll (`KismetMathLibrary.RandomBool` :!pure false))

Enum operations are ``(enumliteral `Enum` "Entry")``, ``(enumcount `Enum`)``, and
``(foreach `Enum` (:`LoopBody` ...))``. Class defaults use ``(defaults `Class` [class-value])``.
Subsystem getters use ``(subsystem `SubsystemClass`)``; local-player subsystems use
``(pcsubsystem `SubsystemClass` controller)``.

Non-member nodes use a `|` token such as `|MakeArray` or `|FormatText`. Query Schema before using an
unfamiliar type. Format Text arguments may be keywords named after the format's `{Name}`
placeholders, in any order; with a wired format, the keywords create the argument pins.

DYNAMIC PINS

`|MakeArray` elements, `select` options on an `int` index, `|ExecutionSequence` and `|MultiGate`
outputs, `int` switch cases, and the keywords of a Format Text whose format is wired are dynamic
pins. A statement has exactly the pins it writes:

    (`|MakeArray` 1 2 3)                 three elements
    (`|MakeArray` 1 2 3 4)               adds a fourth
    (`|MakeArray` 1 3)                   removes the second

Writing one past the last adds a pin. Deleting one removes it, and the later pins shift down
with their values and links: numbered pins take the next lower number, so after deleting
``(:`then_1` ...)`` the old ``(:`then_2` ...)`` is written as ``(:`then_1` ...)``. A node never has
fewer dynamic pins than a new one; an unwired output beyond the last section is removed.

CLASS CHANGES

Changing the class a matched statement names keeps its node. A cast moves to the new class, and an
argument that names a class, such as `|SpawnActorFromClass`'s `Class`, takes the new class; each
keeps the links its new pins accept, as the text writes them:

    (bind _pawn (cast `Pawn` object))       becomes       (bind _pawn (cast `Character` object))

SWITCHES

`int`, `string`, and `name` alias `|SwitchInteger`, `|SwitchString`, and `|SwitchName`; other heads
use a type reference. Integer cases are consecutive from the lowest. String and name case keywords
create their pin names. Gameplay-tag cases must be registered. `Default` names the default arm.

``(select `Type` value :`Case` result ...)`` uses `bool`, `int`, `byte`, or an enum reference as its
index type. Cases are `true`/`false`, numbers, or enum entries. An `int` or `byte` select lists each
numbered option. Read adds `:!type` when replaying the options would infer a different type, as with
literal-only options or options narrower than the Select's type.

BLUEPRINT METADATA

In addition to common metadata, Blueprint supports:

    :!pinned true              keep a node's note bubble visible
    :!event `Entry`            select the entry wrapped by `|CreateDelegate`
    :!type "Pin Type"          element type for `|MakeArray`, `|MakeSet`, `|MakeMap`,
                              `select`, or a macro with wildcard pins
    :!valuetype "Pin Type"     value type for `|MakeMap`
    :!label name               mark a statement as a goto target
    :!via `Pin`                enter a statement through an exec input other than its first
    :!pure Bool                true for a cast's pure form; on a call, the form other than its
                              function's own
    :!enabledstate State       Enabled, Disabled, or DevelopmentOnly; omitted means the default
    :!signature `Owner.Member` select the parameter source of an event entry

Preserve emitted container type metadata; values alone may not replay to the same type. Type
annotations use the pin-type spelling above. `:!signature` is valid only on an event entry head.
Read prints `:!enabledstate` only for a node whose state was set by hand: disabled,
development-only, or Enabled on a call to a development-only function. The development-only state
the engine gives a call to such a function prints nothing. An edit that omits it keeps the state of
the node a matched statement keeps; any other write that omits it gives the node its default state.
A call, an operator, `select`, `not`, a component access, and an entry head can carry it; a `.Name`
selector's state goes on its operand.

COMMENT ATTACHMENT

Comment-box headers cover the next contiguous statement run in the same entry or nested body. A
trailing note attaches to a statement node or a bind's created node; node-free binds and control
forms cannot carry notes.

A header over `_` alone is a free-standing box: one that wraps no node. Write it with one `;` in an
entry's own body, ``;[1 0 0] Notes`` on one line and `_` on the next; the write puts the box beside
the entry. Read prints each such box at the start of the body of the entry it sits nearest, so a
write of that entry that leaves it out removes it, as for a box with statements, and one that
restates it keeps the box where it is. An entry whose flow is in sections, and a graph with no
entry, hold none.
)BPDSL")
			TEXT(R"BPDSL(
COLLAPSED GRAPHS AND MACROS

A collapsed node is an anchored call, ``(`Collapsed|Name` :`Input` value ...)``, with its outputs
bound and its exec outputs as continuations like any call. Its graph reads as an entry of its own,
after the graph holding the node; a macro graph reads the same way with the head `macro`. The
entry's sections are the graph's exec inputs, its parameters are the data inputs, and each flow
ends in ``(exit `Pin` :`Output` value ...)``, which enters that exec output of the graph:

    (event `HandleHit`
      (bind _total (`Collapsed|Score Hit` :`Points` 10)))

    (collapsed `Score Hit`
      (params (Points :type Integer))
      (:`execute`
        (bind _sum (+ Points (`self.Score`)))
        (exit `then` :`Total` _sum)))

    (macro `TwicePrint`
      (:`execute`
        (`KismetSystemLibrary.PrintString` "one")
        (`KismetSystemLibrary.PrintString` "two")
        (exit `then`)))

A collapsed graph with no exec pins reads inline as the values it gives and has no entry of its
own; like any value it goes when no statement reads it, unless it holds a collapsed graph with exec
pins. A macro with no exec pins reads as an entry with no flow, and its nodes stay as they are.
A write edits a macro or a collapsed graph with exec pins in place: the collapsed node and its
graph are kept. Their pins and the graphs themselves are made in the Blueprint editor; `(params
...)` only describes the pins, and such an entry cannot be deleted from text, nor does deleting
another entry remove it. An entry answers only to its own head: an event named like a collapsed
graph is an event. The exit tunnel holds one value per output, so every `(exit ...)` that names an
output gives it the same value. A macro library reads and writes its macros.
Read refuses a collapsed graph or macro graph whose exec flow leaves through its boundary out of
statement order; expand it in the Blueprint editor first.

GOTO AND LABELS

Every node has one statement. An exec wire into a node owned by another chain or entry becomes a
goto:

    (`KismetSystemLibrary.PrintString` "tick" :!label target)
    (if (`KismetMathLibrary.RandomBool`) (goto target))

Place `:!label name` on a call or bind, or after an `if`, `for`, `while`, or `switch` signature.
Labels are graph-unique. Statements enter the first exec input unless ``:!via `Pin` `` names
another; gotos use the same annotation:

    (`/Engine/EditorBlueprintResources/StandardMacros.Gate` :!via `Open` :!label _gate)
    (for (_actor _i) (`self.Candidates`) :!label _scan (if (== _actor (`self.Target`)) (break)))
    (goto _gate)
    (goto _scan :!via `Break`)

Goto, return, and break terminate their statement chain.

STALE REFERENCES

`(stale name)` reads a bound value from another exec scope in the current entry;
``(stale `Entry` Name)`` reads a parameter or binding from another entry. It changes no execution
order and cannot be rebound.

DELEGATES

`|CreateDelegate` wraps an event or function named by `:!event`:

    (event `HandleDestroyed` :!signature `self.OnDestroyed`
      (params (DestroyedActor :type "Actor Object Reference")))

    (event `self.ReceiveBeginPlay`
      (add `self.OnDestroyed` (`|CreateDelegate` :!event `HandleDestroyed`)))

``(delegate `EntryName`)`` references a same-graph custom event's own delegate output.

BLUEPRINT SCOPES

    empty                     every event, function, macro and collapsed graph
    GraphName                 one graph
    GraphName/EntryName       one event or function entry

Writes create missing custom events, but function bodies require existing function graphs. Deleting
a referenced entry fails.

EXAMPLE

    (event `self.ReceiveBeginPlay`
      (bind loc (`Actor.K2_GetActorLocation`))
      (if (> (.z loc) 0)
        (for _ (range 5)
          (`KismetSystemLibrary.PrintString` "tick"))))
)BPDSL");
		return Docs;
	}
}
