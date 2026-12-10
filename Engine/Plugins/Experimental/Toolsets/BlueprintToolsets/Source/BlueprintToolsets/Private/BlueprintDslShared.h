// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Algo/StableSort.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslOps.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "EdGraph/EdGraphNode.h"
#include "GraphDsl/DslCommentHeader.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/GraphDslLowerKit.h"

namespace UE::GraphDsl::BlueprintDsl
{
	/** The ':!' keywords this dialect owns. The core's keywords (:!pos, :!pinned) stay reachable
	 *  through this namespace. */
	namespace Meta
	{
		using namespace UE::GraphDsl::Meta;

		inline constexpr const TCHAR* EventToken = TEXT(":!event");
		inline constexpr const TCHAR* LabelToken = TEXT(":!label");
		inline constexpr const TCHAR* TypeToken = TEXT(":!type");
		inline constexpr const TCHAR* ValueTypeToken = TEXT(":!valuetype");
		inline constexpr const TCHAR* SignatureToken = TEXT(":!signature");
		inline constexpr const TCHAR* ViaToken = TEXT(":!via");
		inline constexpr const TCHAR* PureToken = TEXT(":!pure");
		inline constexpr const TCHAR* EnabledStateToken = TEXT(":!enabledstate");

		TConstArrayView<FDslMetaKeywordDesc> Keywords();

		void AppendEvent(TArray<FDslForm>& Items, const FString& EventName);

		void AppendLabel(TArray<FDslForm>& Items, const FString& Label);

		// Appends the exec input a statement or goto enters when it is not the node's first one.
		void AppendVia(TArray<FDslForm>& Items, const FString& PinName);

		/** Appends the terminal (element) type a wildcard container node resolved to, so the type
		 * survives in text instead of following from the order the connections are replayed in. */
		void AppendTerminalType(TArray<FDslForm>& Items, const FString& TypeText);

		void AppendValueTerminalType(TArray<FDslForm>& Items, const FString& TypeText);

		/** Appends the reference to the function whose parameters an entry borrows, for an entry that
		 *  carries its own name (a handler named after the event it answers). */
		void AppendSignature(TArray<FDslForm>& Items, const FString& Spelling);

		// Appends :!pure bPure: a cast's pure form, or a call's form when it differs from its function's.
		void AppendPure(TArray<FDslForm>& Items, bool bPure = true);

		// Appends :!enabledstate with State spelled as the engine names it.
		void AppendEnabledState(TArray<FDslForm>& Items, ENodeEnabledState State);

		// Reads a state's spelling, ignoring case. False when Text names no state.
		bool ParseEnabledState(const FString& Text, ENodeEnabledState& OutState);

		/** Whether a node's enabled state is one a text has to spell: anything but the state the engine gives a fresh node
		 *  of its kind. That is Enabled, or DevelopmentOnly for a call to a development-only function, so a user's
		 *  Enabled on such a call is spelled. */
		bool SpellsEnabledState(const UEdGraphNode& Node);

		// The state the engine gives a fresh node of Node's kind: DevelopmentOnly for a call to a development-only function.
		ENodeEnabledState DefaultEnabledState(const UEdGraphNode& Node);
	}

	inline constexpr const TCHAR* ExecType = TEXT("Exec");

	/** The library's tokens for the node classes the dialect itself creates or classifies. The
	 *  library derives each from its node class, so the text is never spelled here. */
	FString ReturnNodeType();
	FString RerouteNodeType();
	inline constexpr const TCHAR* OutputDelegatePin = TEXT("OutputDelegate");

	FString BranchType();
	// Loops are macros of the engine's standard library, spelled as that library's member references.
	FString ForLoopType();
	FString ForEachLoopType();
	FString WhileLoopType();
	FString SequenceType();
	FString MultiGateType();
	FString MakeArrayType();
	FString CreateDelegateType();
	FString SelfRefType();
	FString ForLoopBreakType();
	FString ForEachBreakType();
	// The reference the library spells for the boolean NOT function.
	FString NotBooleanType();

	inline constexpr const TCHAR* PinThen = TEXT("then");
	inline constexpr const TCHAR* PinElse = TEXT("else");
	inline constexpr const TCHAR* PinLoopBody = TEXT("LoopBody");
	inline constexpr const TCHAR* PinCompleted = TEXT("Completed");
	inline constexpr const TCHAR* PinCondition = TEXT("Condition");
	inline constexpr const TCHAR* PinFirstIndex = TEXT("FirstIndex");
	inline constexpr const TCHAR* PinLastIndex = TEXT("LastIndex");
	inline constexpr const TCHAR* PinIndex = TEXT("Index");
	inline constexpr const TCHAR* PinArray = TEXT("Array");
	inline constexpr const TCHAR* PinArrayElement = TEXT("Array Element");
	inline constexpr const TCHAR* PinArrayIndex = TEXT("Array Index");

	// Whether NodeClass, a node info's class name, is exactly Class.
	bool NodeClassIs(const FString& NodeClass, const UClass& Class);

	/** The container a Make node builds, or None for any other node. These three nodes take their
	 *  element type from the first connection they receive, which is what :!type has to override. */
	EBpContainerKind MakeContainerKindOfClass(const FString& NodeClass);

	/** True when a Make Map input pin holds a value rather than a key. Its inputs alternate
	 *  Key 0, Value 0, Key 1, ...; the engine assigns those names, so the name identifies the half
	 *  even for a pin split into members. */
	bool IsMapValuePinName(const FString& PinName);

	/** The terminal type a bare literal spells on a wildcard container pin (a quoted literal is a
	 *  String, a whole number an Integer, a decimal a double-precision Float, true/false a
	 *  Boolean), or null for a kind that spells none. Lowering types a literal-only half from
	 *  this; a read writes :!type on an unwired half exactly when no literal spells its type. */
	const TCHAR* LiteralTerminalType(EDslFormKind Kind);
	// As above, and Text for a (loctable ...) form.
	const TCHAR* LiteralTerminalType(const FDslForm& Form);
	bool LiteralSpellsTerminalType(const FString& TypeText);

	/** The direct parent of each comment box, INDEX_NONE for a root. A registered box's parent
	 *  is the smallest registered set strictly containing its own (equal sizes break by path
	 *  name); a box with no registration takes the smallest strictly larger rectangle enclosing
	 *  its own. Raise and layout share this so a read nests boxes the way the write registered
	 *  them, whatever the rectangles came out as. */
	TArray<int32> CommentBoxParents(TConstArrayView<UEdGraphNode*> Boxes,
		TConstArrayView<TSet<const UEdGraphNode*>> Registered, TConstArrayView<FIntRect> Rects);

	// The library verb a member-op kind asks for; None for a plain reference.
	UE::BlueprintReferences::EReferenceVerb VerbForMemberOpKind(EBpMemberOpKind Kind);

	/** The member-op kind a statement or expression head names, when the head is a library verb
	 *  word that wraps a reference ("set", "add", "make", "cast", ...); null otherwise. */
	const EBpMemberOpKind* MemberVerbKind(const FString& Head);

	// The member-op kind a node's type id lowers and re-reads through, from the verb it begins with.
	EBpMemberOpKind MemberOpKindForTypeId(const FString& TypeId);
	/** Timelines and add-component nodes are declarations. Their DSL heads identify existing
	 *  nodes, cleanup preserves them, and a missing match is an authoring error. */
	inline constexpr const TCHAR* TimelineAnchorPrefix = TEXT("Timeline|");
	inline constexpr const TCHAR* AddComponentAnchorPrefix = TEXT("AddComponent|");
	inline constexpr const TCHAR* TemplateNamePinName = TEXT("TemplateName");

	enum class EBpAnchorKind : uint8
	{
		None,
		Timeline,
		AddComponent,
		// A collapsed node with exec pins, named by its collapsed graph; see IsCollapsedAnchor.
		Collapsed,
	};

	// The anchor kind of a node class; a collapsed node's kind depends on its pins, so it reads None here.
	EBpAnchorKind AnchorKindOfClass(const FString& NodeClass);

	EBpAnchorKind ParseAnchorHead(const FString& TypeId, FString& OutName);

	FString AnchorHead(EBpAnchorKind Kind, const FString& Name);

	FString AnchorNodeName(EBpAnchorKind Kind, const UEdGraphNode* Node);

	// Boxes with exactly this color omit the color tag; untagged headers keep this default.
	inline const FLinearColor BpDefaultCommentColor(0.15f, 0.15f, 0.15f, 0.5f);

	/** Whether K2 stores this struct's pin defaults in a format of its own (Vector, Vector3f,
	 *  Rotator, Transform, LinearColor) rather than as the struct's export text. The schema
	 *  validates those itself; the bridge in PinDefaultForm/PinValueFormText speaks them. */
	bool HasK2PinTextFormat(const UScriptStruct& Struct);

	/** The form a pin's stored default reads as: bool, number, string, or for a struct pin the
	 *  shared property codec's value form. Struct text the pin's type cannot parse sets OutError
	 *  and returns the placeholder; a caller with no way to fail treats that as a mismatch. */
	FDslForm PinDefaultForm(const FString& Value, const FString& TypeId, const FBpPinFacts& Facts, FString* OutError = nullptr);

	FDslForm InvertExpr(const FDslForm& Expr);

	// Inclusive LastIndex -> exclusive stop: an Int increments (4 -> 5), else (+ e 1).
	FDslForm IncrementExpr(const FDslForm& Expr);

	FString SanitizePinName(const FString& Name, const TCHAR* Default = TEXT("tmp"));

	const TArray<FString>& SupportedMetaKeywords();

	/** The ':!' keywords an entry head takes: :!enabledstate, and :!signature, which selects the
	 *  entry kind and so is refused anywhere else instead of dropped. */
	const TArray<FString>& EntryMetaKeywords();

	// The default exec input a plain wire or (goto ...) without a pin argument enters.
	int32 FirstExecInputIndex(const FBlueprintDslNodeInfo& Info);

	// Real node calls without the create-delegate op accept everything but :!event.
	const TArray<FString>& CallMetaKeywords();

	// Expression shorthand accepts :!pos, :!pinned and :!enabledstate.
	const TArray<FString>& SugarMetaKeywords();

	// Table lookups are case-sensitive; FString-keyed maps are not.
	struct FBpBinOpDesc
	{
		const TCHAR* Op;
		FString GenericTypeId;

		/** The engine's type-promotion operation name, empty for an operator with no promotable
		 *  form. A promotable operator node reports this name rather than a creatable type id, so
		 *  it is how a read recovers GenericTypeId from such a node. */
		const TCHAR* PromotionOp = TEXT("");
		// When a token has several rows, the operand category this row's overload serves.
		EBpPinCategory Overload = EBpPinCategory::Unknown;
	};
	TConstArrayView<FBpBinOpDesc> BinOpDescs();

	/** Whether an operator token compares. A comparison takes exactly two operands, and a third
	 *  input on its node is the tolerance; every other operator takes each input as an operand. */
	bool IsComparisonOp(const FString& Op);

	// The node type an operator lowers to for operands of these categories.
	FString BinOpTypeId(const FString& Op, TConstArrayView<EBpPinCategory> Operands);

	/** The library call `==` or `!=` lowers to for String or Text operands, which the promotable
	 *  operator refuses: the case-insensitive comparison the editor titles with the operator.
	 *  Empty for any other operator or category. */
	FString CaseInsensitiveEqualityTypeId(const FString& Op, EBpPinCategory Category);

	// The operator token a call to one of those case-insensitive comparisons reads back as, or null.
	const TCHAR* CaseInsensitiveEqualityOp(const UFunction& Function);

	// One '.attr' component access: the attribute and the Break call that reads it.
	struct FBpComponentAttrDesc
	{
		const TCHAR* Attr;
		const TCHAR* BreakTypeId;
		const TCHAR* PinName;
	};
	TConstArrayView<FBpComponentAttrDesc> ComponentAttrDescs();

	// Binop node type id -> DSL operator token, or null when the type is not a binop.
	const FString* FindOpForTypeId(const FString& TypeId);

	// DSL operator token -> generic promotable node type, or null.
	const FString* GenericTypeIdForOp(const FString& Op);

	bool IsSubtractTypeId(const FString& TypeId);

	bool IsMakeLiteralType(const FString& TypeId);

	// The short alias ("int", "string", "name") a switch token reads as, or empty.
	FString FindSwitchAlias(const FString& TypeId);

	// The switch token a short alias stands for, or empty for any other head.
	FString SwitchTypeIdForAlias(const FString& Alias);

	// Every token the dialect consumes, the switch tokens included.
	TArray<FString> FixedNodeTypeIds();

	/** Whether Id is the token of Info's node class. An unresolved node reads as '|' and its title,
	 *  which can spell a token's text exactly (a deleted function named "Select"). */
	bool IsNodeToken(const FBlueprintDslNodeInfo& Info, const FString& Id);

	// Whether Info is a node of exactly NodeClass.
	bool NodeIsFixedKind(const FBlueprintDslNodeInfo& Info, const UClass& NodeClass);

	// (Break-node type id, output pin name) -> component attribute name, or null.
	const FString* FindComponentAttr(const FString& TypeId, const FString& PinName);

	/** Whether Name spells a component-access attribute ('.x'-style; case-sensitive). The
	 *  general '(.Pin call)' selection must not collide with the component table's dispatch. */
	bool IsComponentAttrName(const FString& Name);

	TArray<const FBlueprintDslPinInfo*> DataIns(const FBlueprintDslNodeInfo& Info);

	TArray<const FBlueprintDslPinInfo*> DataOuts(const FBlueprintDslNodeInfo& Info);

	// An unwired, unvalued target pin that the node reads as the graph's own self.
	bool IsImplicitSelf(const FBlueprintDslPinInfo& Pin);

	/** The case key a Select option pin spells in (select `Type` value :`Case` result ...): false and
	 *  true by position for a bool index, the number of an "Option N" pin, an enum entry's own name. */
	FString SelectCaseKey(const FString& OptionPinName, int32 OptionIndex, bool bBoolIndex);

	// A Select's Index pin, with the option pins in OutValuePins.
	const FBlueprintDslPinInfo* SplitSelectPins(const TArray<const FBlueprintDslPinInfo*>& Ins, TArray<const FBlueprintDslPinInfo*>& OutValuePins);

	bool IsEntryNode(const FBlueprintDslNodeInfo& Info);

	/** Splits a node's type id, which is the reference the library reads the node as, into the verb it
	 *  begins with (None for a plain reference) and the body after it. An empty id has neither. */
	void SplitTypeId(const FString& TypeId, UE::BlueprintReferences::EReferenceVerb& OutVerb, FString& OutBody);

	// Whether the type id is the library's typed select reference.
	bool IsSelectTypeId(const FString& TypeId);

	/** Whether the type id is the library's entry reference: events, function entries and the other
	 *  places execution enters. */
	bool IsEntryTypeId(const FString& TypeId);

	/** Whether the node is a function graph's entry node, which the dialect heads as (fn ...). */
	bool IsFunctionEntryInfo(const FBlueprintDslNodeInfo& Info);

	/** The borrowed reference and the event's own name of a handler entry, "Signature|<Owner.Member>|<Name>". */
	bool SplitSignatureEntry(const FString& TypeId, FString& OutSpelling, FString& OutName);

	/** An entry node's DSL label from its type id: a custom event's bare name unless it needs the
	 *  marker, a handler's own name, a function entry's member name, else the entry identity. */
	FString EntryLabelFor(const FBlueprintDslNodeInfo& Info);

	/** The identity an (event Label ...) head creates its entry point from, the inverse of
	 *  EntryLabelFor: a handler when it carries a signature, a custom event for a bare name, else
	 *  the label itself. */
	FString EntryIdentityForLabel(const FString& Label, const FString& SignatureSpelling);

	// Whether a custom event's name must keep the Custom| marker in its label: the library decides whether the bare name would read as another entry.
	bool NeedsCustomEventMarker(const FString& Name);

	// The event function name a label addresses: the label minus a leading Custom| marker.
	FString CustomEventFuncNameForLabel(const FString& Label);

	/** Whether an (event Label ...) names an entry kind the editor lets one graph hold more than once with
	 *  the same identity: a widget animation event, whose palette action places as often as it is used, or a
	 *  key event, which the editor places for one key as often as asked and binds each time.
	 *  A document may repeat such a label; each occurrence is its own node, matched to the existing nodes
	 *  of that label in read order (SortEntryNodesInReadOrder). */
	bool IsRepeatableEntryLabel(const FString& Label);

	/** Orders entry nodes as a read prints them: top to bottom, ties in the given order. */
	template <typename NodeType>
	void SortEntryNodesInReadOrder(TArray<NodeType*>& Nodes, TFunctionRef<FIntPoint(const UEdGraphNode*)> PositionOf)
	{
		Algo::StableSort(Nodes, [&PositionOf](const UEdGraphNode* A, const UEdGraphNode* B)
		{
			return PositionOf(A).Y < PositionOf(B).Y;
		});
	}

	bool IsExecPin(const FBlueprintDslPinInfo& Pin);

	FString NodeSchemaText(const FBlueprintDslNodeInfo& Info);

	/** Path order with digit runs compared numerically, so Node_10 follows Node_9 (object
	 *  names auto-number without zero padding). Numerically equal runs order by digit count,
	 *  keeping the order total. */
	bool NumericPathLess(const FString& A, const FString& B);

	// Unreadable nodes terminate undirected reachability along that path.
	TSet<const UEdGraphNode*> UndirectedReachableNodes(const UEdGraphNode* Start,
		TFunctionRef<FBlueprintDslNodeInfo(const UEdGraphNode*)> InfoFor);

	// Geometry fallback when runtime comment-box membership is unavailable.
	TArray<UEdGraphNode*> NodesInBoxRect(const UEdGraphNode* Box, TArrayView<UEdGraphNode* const> Nodes,
		TFunctionRef<bool(const UEdGraphNode*)> IsCommentBox);

	FString FormatLiteral(const FDslForm& Form);

	/** Whether one pin holds an object, class, soft, or interface reference: its empty default
	 *  reads as "" and its text may carry an obj:, class:, or soft: prefix. */
	bool IsReferencePin(const FBpPinFacts& Facts);

	/** The pin text a reference pin takes from literal text: null clears it and an obj:, class:,
	 *  or soft: prefix strips. Unset for a non-reference pin or text that is neither (the caller
	 *  applies it as written), and unset with OutError for "", which has no meaning on a
	 *  reference pin. */
	TOptional<FString> ReferencePinText(const FBpPinFacts& Facts, const FString& Text, FString& OutError);

	bool IsPinValueForm(const FDslForm& Form);

	/** Whether Form is headed loctable: text a string table owns, (loctable "TableId" "Key").
	 *  A malformed one still answers true, so the write refuses it as a value form. */
	bool IsStringTableForm(const FDslForm& Form);

	// The table id and key a (loctable ...) form names; false with OutError when it is malformed.
	bool ParseStringTableForm(const FDslForm& Form, FString& OutTableId, FString& OutKey, FString& OutError);

	FDslForm MakeStringTableForm(const FString& TableId, const FString& Key);

	bool IsStaleForm(const FDslForm& Form);

	// The head of (links source ...), the argument form that wires several sources into one input pin.
	inline constexpr const TCHAR* LinksHead = TEXT("links");

	/** Whether Form is headed links. It fills a pin rather than making a node, so it is no
	 *  expression form; each of its sources is. */
	bool IsLinksForm(const FDslForm& Form);

	// A list-like form that evaluation turns into a node and output connection.
	inline bool IsExprForm(const FDslForm& Form)
	{
		return IsListLike(Form) && !IsPinValueForm(Form) && !IsStaleForm(Form) && !IsLinksForm(Form);
	}

	/** Render a tuple or (struct ...) form as the pin's default text through the shared property
	 *  codec. Facts supplies the struct type; TypeId only names the pin in error text. */
	bool PinValueFormText(const FDslForm& Form, const FBpPinFacts& Facts, const FString& TypeId,
		FString& OutText, FString& OutError);

	/** A variable's default is its property's export text, which differs from a pin's text only for
	 *  the struct types HasK2PinTextFormat names. Text either side cannot read passes through. */
	FString VariableTextToPinText(const FBpPinFacts& Facts, const FString& Text);
	FString PinTextToVariableText(const FBpPinFacts& Facts, const FString& Text);

	/** Whether a type word reads back as the type it spells, so a write can parse what a read prints. Some types
	 *  have no spelling: a Self reference, a delegate's signature, a soft reference with no class. */
	bool IsWritableTypeText(const FString& TypeText);

	// The heads of the sections an entry's header declares its signature with: params, returns and locals.
	bool IsSignatureSectionHead(const FString& Head);

	/** The WidgetDesignerUnsupported message for Name, which addresses Widget Blueprint designer data
	 *  (see UE::BlueprintDsl::IsWidgetDesignerName). */
	FString WidgetDesignerRefusalMessage(const FString& Name);
}
