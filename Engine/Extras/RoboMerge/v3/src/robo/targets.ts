// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Branch, MergeAction, MergeMode } from './branch-interfaces';
import { BranchGraphInterface, ChangeInfo, PendingChange, Target, TargetInfo } from './branch-interfaces';
import { EdgeOptions, EdgeProperties, NodeOptions } from './branchdefs'
import { BotName, Edge, GraphAPI, Node, makeTargetName } from './graph';
import { ContextualLogger, sanitizeError } from '../common/logger';
import { Change, PerforceContext } from '../common/perforce';
import { RoboArgs } from './roboargs';

// const NEW_STUFF = false

export function getIntegrationOwner(targetBranch: Branch, sourceBranch: Branch, overriddenOwner?: string): string | null
export function getIntegrationOwner(pending: PendingChange): string
export function getIntegrationOwner(arg0: Branch | PendingChange, sourceBranch?: Branch, overriddenOwner?: string) {
	// order of priority for owner:

	//  1)	a) Change flagged 'manual', i.e. will create a shelf
	//			- the 'manual' flag itself is problematic, really ought to be a per target thing somehow
	//		b) shelf/stomp request
	//		c) edge reconsider
	//	2) resolver - need resolver to take priority, even over node reconsider, since recon might be from branch with
	//					multiple targets, so instigator might not even know about target with resolver
	//	3) node reconsider
	//	4) propagated/manually added tag
	//	5) author - return null here for that case

	let targetBranch: Branch | null = null
	let pending: PendingChange | null = null
	if ((arg0 as PendingChange).action) {
		pending = arg0 as PendingChange
	}
	else {
		targetBranch = arg0 as Branch
	}

	// Manual requester or edge reconsider
	if (pending) {
		if (pending.action.mergeMode === 'manual' ||
			pending.change.forceCreateAShelf ||
			pending.change.userRequest == 'edge-reconsider'
		) {
			return pending.change.owner
		}

		targetBranch = pending.action.branch
		sourceBranch = pending.change.branch
		overriddenOwner = pending.change.owner
	}

	let resolver = targetBranch!.resolver
	if (sourceBranch) {
		const edgeprops = sourceBranch.edgeProperties.get(targetBranch!.upperName)
		if (edgeprops) {
			resolver = edgeprops.resolver || resolver || null
		}	
	}

	return resolver || overriddenOwner || null
}

export function getNodeBotFullName(botname: string, branchName: string) {
	return `${botname} ${branchName}`
}

export function ignoreUnknownTargetsFor(sourceBranch: Branch): boolean {
	return RoboArgs.ignoreUnknownTargets
		|| !!sourceBranch.parent.config.ignoreUnknownTargets
		|| !!sourceBranch.config.ignoreUnknownTargets
}

// Names a single node has been told to ignore as merge targets (uppercased).
// Surgical alternative to the bot-wide branchNamesToIgnore or a fake edge.
export function nodeBranchNamesToIgnore(sourceBranch: Branch): string[] {
	return (sourceBranch.config.branchNamesToIgnore || []).map(s => s.toUpperCase())
}

export function getNodeBotFullNameForLogging(botname: string, branchName: string) {
	return `${botname}:${branchName}`
}

// #commands in commit messages we should neuter so they don't spam (use only UPPERCASE)
const NEUTER_COMMANDS = [
	"CODEREVIEW",
	"FYI",
	"QAREVIEW",
	"RN",
	"DESIGNCHANGE",
	"REVIEW",
]

const ROBO_TAGS = [
	'ROBOMERGE-AUTHOR',
	'ROBOMERGE-BOT',
	'ROBOMERGE-COMMAND',
	'ROBOMERGE-CONFLICT',
	'ROBOMERGE-EDIGRATE',
	'ROBOMERGE-OWNER',
	'ROBOMERGE-SOURCE',
	'ROBOMERGE-SUBMITTED-BY',
]

type ChangeFlag = 'manual' | 'null' | 'ignore' | 'disregardexcludedauthors' | 'disregardassetblock'

// mapping of #ROBOMERGE: flags to canonical names
// use these with a pound like #ROBOMERGE: #stage
const FLAGMAP: {[name: string]: ChangeFlag} = {
	// don't merge, only shelf this change and review the owner
	manual: 'manual',
	nosubmit: 'manual',
	stage: 'manual',

	// expand any automerge targets as null merges
	'null': 'null',

	// ignore this commit, do not merge anywhere (special "#ROBOMERGE: ignore" syntax without pound also triggers this)
	ignore: 'ignore',
	deadend: 'ignore',

	// process this change even if the author is on the excluded list
	disregardexcludedauthors: 'disregardexcludedauthors',

	// process this change even if block assets is enabled for the edge and it contains assets
	disregardassetblock: 'disregardassetblock',
}

const ALLOWED_RAW_FLAGS = ['null','ignore','deadend']



function parseTargetList(targetString: string) {
	return targetString.split(/[ ,]/).filter(Boolean)
}

// Damerau-Levenshtein edit distance. Used by the tokenizer to flag typo'd #ROBOMERGE
// prefixes (e.g. #ROBOMERG, #ROBOMRGE, #ROBMERGE) so they don't pass through as
// ordinary description text. Tags that *start* with ROBOMERGE but have a typo past
// the prefix are caught downstream by the existing "Unknown command" path.
function damerauLevenshtein(a: string, b: string): number {
	const m = a.length, n = b.length
	if (m === 0) return n
	if (n === 0) return m

	const d: number[][] = []
	for (let i = 0; i <= m; i++) {
		d[i] = [i]
	}
	for (let j = 1; j <= n; j++) {
		d[0][j] = j
	}

	for (let i = 1; i <= m; i++) {
		for (let j = 1; j <= n; j++) {
			const cost = a[i-1] === b[j-1] ? 0 : 1
			d[i][j] = Math.min(
				d[i-1][j] + 1,        // deletion
				d[i][j-1] + 1,        // insertion
				d[i-1][j-1] + cost    // substitution
			)
			if (i > 1 && j > 1 && a[i-1] === b[j-2] && a[i-2] === b[j-1]) {
				d[i][j] = Math.min(d[i][j], d[i-2][j-2] + 1)  // transposition
			}
		}
	}

	return d[m][n]
}

const ROBOMERGE_TYPO_THRESHOLD = 2


type Token_Command = {
	bot: string
	param: string
}

type Token_Other = {
	initialWhitespace: string
	tag: string
	rest: string

	isRobo: boolean
}

// Own keys only: a plain object also answers 'constructor', 'toString', '__proto__' and so on.
function getMacro(macros: {[name: string]: string[]}, name: string): string[] | undefined {
	const key = name.toLowerCase()
	return Object.prototype.hasOwnProperty.call(macros, key) ? macros[key] : undefined
}

type MacroExpansion = {
	commands: Token_Command[]
	error?: string
}

/** `command` expanded with the bot's own macros, or undefined if it is not one of them. Lines
 *  for the same bot that name another of its macros are expanded too; another bot's line names
 *  that bot's macro and is left alone. */
function expandMacro(command: Token_Command, macros: {[name: string]: string[]}, ownBotNames: string[]): MacroExpansion | undefined {
	const isOwnMacro = (cmd: Token_Command) => ownBotNames.indexOf(cmd.bot) >= 0 && getMacro(macros, cmd.param)
	if (!isOwnMacro(command)) {
		return undefined
	}

	const result: MacroExpansion = {commands: []}
	const expand = (cmd: Token_Command, chain: string[]): boolean => {
		const lines = isOwnMacro(cmd)
		if (!lines) {
			result.commands.push(cmd)
			return true
		}
		const loopStart = chain.findIndex(name => name.toLowerCase() === cmd.param.toLowerCase())
		if (loopStart >= 0) {
			result.error = `Macro '${cmd.param}' expands into itself: ${[...chain.slice(loopStart), cmd.param].join(' -> ')}`
			return false
		}
		for (const line of lines) {
			const tokens = tokenizeLine(line)
			if (!Array.isArray(tokens)) {
				result.error = `Invalid macro '${cmd.param}': line '${line}' is not a valid robomerge directive`
				return false
			}
			for (const token of tokens) {
				if (token.bot === undefined) {
					result.error = `Invalid macro '${cmd.param}'`
					return false
				}
				if (!expand(token, [...chain, cmd.param])) {
					return false
				}
			}
		}
		return true
	}
	expand(command, [])
	return result
}

/** A node's macros as nodebot uses them: the node's own, then the bot's for names it doesn't
 *  define. Own keys only, so names like 'constructor' are ordinary macro names. */
export function combineMacros(nodeMacros: {[name: string]: string[]} | undefined, botMacros: {[name: string]: string[]}) {
	const combined: {[name: string]: string[]} = Object.create(null)
	for (const name of Object.keys(nodeMacros || {})) {
		combined[name.toLowerCase()] = nodeMacros![name]
	}
	for (const name of Object.keys(botMacros)) {
		if (!Object.prototype.hasOwnProperty.call(combined, name)) {
			combined[name] = botMacros[name]
		}
	}
	return combined
}

/** Macro loops within one bot, for each node's combined macros. Walks macro names, each once per
 *  node, rather than expanding: a loop-free macro can expand to an exponential number of lines. */
export function findMacroLoops(botMacros: {[name: string]: string[]},
		nodes: {name: string, macros?: {[name: string]: string[]}}[], ownBotNames: string[]) {
	const loopsIn = (macros: {[name: string]: string[]}) => {
		const loops = new Set<string>()
		const done = new Set<string>()
		const visit = (name: string, path: string[]) => {
			const loopStart = path.indexOf(name)
			if (loopStart >= 0) {
				// start at the alphabetically first name, so each loop reads the same way
				const loop = path.slice(loopStart)
				const first = loop.indexOf([...loop].sort()[0])
				const rotated = [...loop.slice(first), ...loop.slice(0, first)]
				loops.add(`Macro loop: ${[...rotated, rotated[0]].join(' -> ')}`)
				return
			}
			if (done.has(name)) {
				return
			}
			for (const line of getMacro(macros, name) || []) {
				const tokens = tokenizeLine(line)
				for (const token of Array.isArray(tokens) ? tokens : []) {
					if (ownBotNames.indexOf(token.bot) >= 0 && getMacro(macros, token.param)) {
						visit(token.param.toLowerCase(), [...path, name])
					}
				}
			}
			done.add(name)
		}
		for (const name of Object.keys(macros)) {
			visit(name, [])
		}
		return loops
	}

	const botWide = loopsIn(combineMacros(undefined, botMacros))
	const result = [...botWide]
	for (const node of nodes) {
		// a node with no macros of its own uses the bot's, already checked
		if (node.macros && Object.keys(node.macros).length > 0) {
			for (const loop of loopsIn(combineMacros(node.macros, botMacros))) {
				if (!botWide.has(loop)) {
					result.push(`${loop} (on node ${node.name})`)
				}
			}
		}
	}
	return result
}

/** One bot's macros for the cross-bot cycle check: its names and every macro table it has. */
export type BotMacros = {
	botname: string
	aliases: string[]
	tables: {[name: string]: string[]}[] // bot-wide, then each node's
}

export function botMacrosOf(botname: string, aliases: string[], botMacros: {[name: string]: string[]},
		nodes: {macros?: {[name: string]: string[]}}[]): BotMacros {
	// node macros are not lowercased at load
	const lowered = (table: {[name: string]: string[]}) => {
		const result: {[name: string]: string[]} = Object.create(null)
		for (const name of Object.keys(table)) {
			result[name.toLowerCase()] = table[name]
		}
		return result
	}
	return {botname, aliases, tables: [botMacros, ...nodes.map(node => node.macros || {})].map(lowered)}
}

/** Macros from other bots' branchmap texts, keyed by file name. A file that doesn't parse is
 *  left out: its own bot reports that. */
export function botMacrosFromBranchmaps(texts: Map<string, string>): BotMacros[] {
	const result: BotMacros[] = []
	for (const [file, text] of texts) {
		let raw: any
		try {
			raw = JSON.parse(text.replace(/^\uFEFF/, ''))
		}
		catch {
			continue
		}
		const aliases = [raw.alias, ...(Array.isArray(raw.aliases) ? raw.aliases : [])].filter(a => typeof a === 'string')
		const branches = Array.isArray(raw.branches) ? raw.branches : []
		result.push(botMacrosOf(file.replace(/\.branchmap\.json$/i, '').toUpperCase(), aliases,
			raw.macros && typeof raw.macros === 'object' ? raw.macros : {}, branches))
	}
	return result
}

/** Macro loops that pass through more than one bot (X's macro names Y's, which leads back to it).
 *  A bot passes another bot's macro on through real merges, so such a loop can go round for ever
 *  where the merges don't stop it (cross-server transfers submit even unchanged files). Each bot's
 *  validation only sees its own macros, so this needs all of them. */
export function findCrossBotMacroCycles(bots: BotMacros[]): string[] {
	const byName = new Map<string, BotMacros>()
	for (const bot of bots) {
		for (const name of [bot.botname, ...bot.aliases]) {
			byName.set(name.toUpperCase(), bot)
		}
	}
	const definitions = (bot: BotMacros, name: string) =>
		bot.tables.map(table => getMacro(table, name)).filter(lines => lines) as string[][]

	// a macro is a (bot, name) pair; it names another wherever any of its definitions does
	const key = (bot: BotMacros, name: string) => `${bot.botname.toUpperCase()}:${name.toLowerCase()}`
	const named = (bot: BotMacros, name: string) => {
		const result: [BotMacros, string][] = []
		for (const lines of definitions(bot, name)) {
			for (const line of lines) {
				const tokens = tokenizeLine(line)
				if (!Array.isArray(tokens)) {
					continue
				}
				for (const token of tokens) {
					const target = !token.bot || token.bot === 'ALL' ? bot : byName.get(token.bot)
					if (target && definitions(target, token.param).length > 0) {
						result.push([target, token.param])
					}
				}
			}
		}
		return result
	}

	const cycles = new Set<string>()
	const done = new Set<string>()
	const visit = (bot: BotMacros, name: string, path: [BotMacros, string][]) => {
		const here = key(bot, name)
		const onPath = path.findIndex(([b, n]) => key(b, n) === here)
		if (onPath >= 0) {
			const loop = [...path.slice(onPath), [bot, name] as [BotMacros, string]]
			if (loop.some(([b]) => b !== bot)) {
				cycles.add('Macros pass changes between bots in a loop: ' +
					loop.map(([b, n]) => `${b.botname.toUpperCase()}:${n.toLowerCase()}`).join(' -> '))
			}
			return
		}
		if (done.has(here)) {
			return
		}
		for (const [nextBot, nextName] of named(bot, name)) {
			visit(nextBot, nextName, [...path, [bot, name]])
		}
		done.add(here)
	}
	for (const bot of bots) {
		for (const table of bot.tables) {
			for (const name of Object.keys(table)) {
				visit(bot, name, [])
			}
		}
	}
	return [...cycles]
}

// don't think this supports bare robomerge command with no args to disable
//   default flow

// result is whether we found and ignored a bare robomerge command
function tokenizeLine(line: string): Token_Command[] | Token_Other | null {

	// trim end - keep any initial whitespace
	const comp = line.replace(/\s+$/, '')

	// check for control hashes
	const match = comp.match(/^(\s*)#([-\w[\]]+)[:\s]*(.*)$/)
	if (!match) {
		return null
	}

	const initialWhitespace = match[1] 
	const tag = match[2].toUpperCase()
	const rest = match[3].trim()

	// check for any non-robomerge # tags we care about
	if (initialWhitespace) {
		// Indented tags never act as robo directives — preserve existing behavior.
		return {initialWhitespace, tag, rest, isRobo: false}
	}
	if (!tag.startsWith('ROBOMERGE')) {
		// Tag doesn't start with ROBOMERGE — but it might be a typo. Compare the leading
		// word (before `[` or `-`) against ROBOMERGE; if close enough, route it through
		// the "Unknown command" path so the user gets a syntax error instead of having
		// the directive silently treated as ordinary description text.
		const leadingWord = tag.split(/[-[]/)[0]
		if (Math.abs(leadingWord.length - 'ROBOMERGE'.length) <= ROBOMERGE_TYPO_THRESHOLD
				&& damerauLevenshtein(leadingWord, 'ROBOMERGE') <= ROBOMERGE_TYPO_THRESHOLD) {
			return {initialWhitespace, tag, rest, isRobo: true}
		}
		return {initialWhitespace, tag, rest, isRobo: false}
	}

	const bareCommand = tag === 'ROBOMERGE'
	let botName = ''
	if (!bareCommand)
	{
		const specificBotMatch = tag.match(/ROBOMERGE\[([-_a-z0-9]+)\]/i)
		if (specificBotMatch) {
			botName = specificBotMatch[1].toUpperCase()
		}
	}
	if (!bareCommand && !botName) {
		return {initialWhitespace, tag, rest, isRobo: true}
	}

	return parseTargetList(rest).map(param => ({bot: botName, param}))
}

// Detect a [Backout] description and extract the reverted CL number. Called from
// DescriptionParser.parse(), so a custom parser that skips super.parse() opts out
// of default detection (it can call detectBackout itself if it wants it).
export function detectBackout(description: string): { isBackout: boolean, sourceCl: number | null } {
	if (!description) {
		return { isBackout: false, sourceCl: null }
	}

	const inlineRegex = /^\s*\[Backout\][^\n]*?(?:CL\s*[#:]?\s*|change(?:list)?\s*[#:]?\s*|of\s+)(\d{4,})/i
	const inlineMatch = description.match(inlineRegex)
	if (inlineMatch) {
		return { isBackout: true, sourceCl: parseInt(inlineMatch[1], 10) }
	}

	const headerMatch = description.match(/^\s*\[Backout\]/i)
	if (!headerMatch) {
		return { isBackout: false, sourceCl: null }
	}

	// Header matched but no inline CL -- scan the first few lines for a CL reference.
	const lines = description.split(/\r?\n/).slice(0, 5)
	const fallback = /CL\s*[#:]?\s*(\d{4,})/i
	for (const line of lines) {
		const m = line.match(fallback)
		if (m) {
			return { isBackout: true, sourceCl: parseInt(m[1], 10) }
		}
	}

	return { isBackout: true, sourceCl: null }
}

export class DescriptionParser {
	source = ''
	owner: string | null = null
	authorTag: string | null = null

	descFinal: string[] = []

	propagatingNullMerge = false
	useDefaultFlow = true

	// arguments: string[] = []

	// per target bot arguments
	arguments: string[] = []
	otherBotArguments: Token_Command[] = []

	expandedMacros: string[] = []

	errors: string[] = []

	hasDefaultBotDirective = false

	isBackout = false
	backoutSourceCl: number | null = null

	constructor(
		private isDefaultBot: boolean,
		private graphBotName: string,
		private cl: number,
		private aliasesUpper: string[],
		private macros: {[name: string]: string[]}

	) {
	}

	/** override anything parsed from robomerge tags */
	override(other: DescriptionParser) {

		this.useDefaultFlow = other.useDefaultFlow
		this.arguments = other.arguments
		this.expandedMacros = other.expandedMacros
		this.otherBotArguments = other.otherBotArguments

		this.errors = other.errors
		this.hasDefaultBotDirective = other.hasDefaultBotDirective
	}

	append(other: DescriptionParser) {
		// ignore default flow here
		this.arguments = [...this.arguments, ...other.arguments]
		this.expandedMacros = [...this.expandedMacros, ...other.expandedMacros]
		this.otherBotArguments = [...this.otherBotArguments, ...other.otherBotArguments]

		this.errors = [...this.errors, ...other.errors]
		this.hasDefaultBotDirective = this.hasDefaultBotDirective || other.hasDefaultBotDirective
	}

	private processNonRoboToken(token: Token_Other) {
		if (token.isRobo) {
			if (ROBO_TAGS.indexOf(token.tag) >= 0) {
				if (token.tag === 'ROBOMERGE-AUTHOR') {
					// tag intended to be purely for propagating
					this.authorTag = token.rest
				}
				else if (token.tag === 'ROBOMERGE-OWNER') {
					this.owner = token.rest.toLowerCase()
				}
				else if (token.tag === 'ROBOMERGE-SOURCE') {
					this.source = `${token.rest} via CL ${this.cl}`
				}
				else if (token.tag === 'ROBOMERGE-BOT') {
					// if matches description written in _mergeCl
					if (token.rest.startsWith(this.graphBotName + ' (')) {
						this.useDefaultFlow = false
					}
				}
			}
			else {
				// add syntax error for unknown command
				this.errors.push(`Unknown command '${token.tag}`)
			}
			return false
		}

		// check for commands to neuter
		if (NEUTER_COMMANDS.indexOf(token.tag) >= 0) {
			// neuter codereviews so they don't spam out again
			this.descFinal.push(`${token.initialWhitespace}[${token.tag}] ${token.rest}`)
			return false
		}
		if (token.tag.match(/REVIEW-(\d+)/)) {
							// remove swarm review numbers entirely (they can't be neutered and generate emails)
			if (token.rest) {
				this.descFinal.push(`${token.initialWhitespace}[REVIEW] ${token.rest}`)
			}
			return false
		}

		return true
	}

	parse(desc: string, lineEnd?: string) {
		for (const line of desc.split(lineEnd || '\n').map(s => s.trim())) {
			const result = tokenizeLine(line)
			if (!result) {
				// strip beginning blanks
				if (this.descFinal.length > 0 || line.trim()) {
					if (line.indexOf('[NULL MERGE]') !== -1) {
						this.propagatingNullMerge = true
					}
					this.descFinal.push(line)
				}
				continue
			}

			const otherResult = result as Token_Other
			if (otherResult.tag) {
				if (this.processNonRoboToken(otherResult)) {
					// default behavior is to keep any hashes we don't recognize
					this.descFinal.push(line)
				}
				continue
			}

			const thisBotNames = ['', this.graphBotName, ...this.aliasesUpper, 'ALL']
			const commands: Token_Command[] = []
			for (const tokenCommand of (result as Token_Command[])) {
				const expansion = expandMacro(tokenCommand, this.macros, thisBotNames)
				if (expansion) {
					if (expansion.error) {
						this.errors.push(expansion.error)
						return
					}
					commands.push(...expansion.commands)
					this.expandedMacros.push(tokenCommand.param)
				}
				else {
					commands.push(tokenCommand)
				}
			}

			for (const command of commands) {
				if (thisBotNames.indexOf(command.bot) < 0) {
					// other bot
					this.otherBotArguments.push(command)
					continue
				}

				// ignore bare ROBOMERGE tags if we're not the default bot (should not affect default flow)
				if (!command.bot && !isFlag(command.param)) {
					if (this.isDefaultBot) {
						this.useDefaultFlow = false
					}
					else {
						this.hasDefaultBotDirective = true
						continue
					}
				}
				this.arguments.push(command.param)
			}
		}

		// Default backout detection. Custom parsers that override parse()
		// without super.parse() opt out and own their own detection rules.
		const backout = detectBackout(desc)
		this.isBackout = backout.isBackout
		this.backoutSourceCl = backout.sourceCl
	}

	static async getAuthor(_change: Change, _logger: ContextualLogger) : Promise<string|undefined> {
		return undefined
	}
}

export const descriptionParsers = new Map<string, typeof DescriptionParser>()

/** Validate a macros block. Returns one error string per malformed macro line. */
export function validateMacros(macros: {[name: string]: string[]}): string[] {
	const errors: string[] = []
	for (const name of Object.keys(macros)) {
		const lines = macros[name]
		for (const line of lines) {
			const result = tokenizeLine(line)
			if (!Array.isArray(result)) {
				errors.push(`Macro '${name}' has invalid line '${line}': not a robomerge directive`)
			}
		}
	}
	return errors
}

export function parseDescription(desc: string,
	args: {
		isDefaultBot: boolean, 
		graphBotName: string, 
		cl: number, 
		aliasesUpper: string[],
		macros: {[name: string]: string[]},
		logger: ContextualLogger
		parser?: string|null,
		lineEnd?: string
	}) {

	const descriptionParser = args.parser && descriptionParsers.get(args.parser) || DescriptionParser
	const lineParser = new descriptionParser(args.isDefaultBot, args.graphBotName, args.cl, args.aliasesUpper, args.macros)
	lineParser.parse(desc, args.lineEnd)
	return lineParser
}

function isFlag(arg: string) {
	return ALLOWED_RAW_FLAGS.indexOf(arg.toLowerCase()) >= 0 || '$#'.indexOf(arg[0]) >= 0
}

export type ChangelistFilterResult = {
	result: 'allow' | 'approve' | 'block' | 'skip',
	message?: string
}

export type FilterContext = {
	p4: PerforceContext
	logger: ContextualLogger
	userTags?: Set<string>
}

// Tri-state membership result. 'unknown' means the filter could not decide with the given
// context (e.g. a tag filter with no tags supplied), as opposed to a definite 'nonmember'.
export type Membership = 'member' | 'nonmember' | 'unknown'

// Runtime context for a submit-phase filter (see ChangelistFilter.submitPhase). Unlike the
// pre-integration filters, this runs after integrate has opened files in the target CL, so it
// can inspect the actual integrated file set.
export type SubmitFilterContext = {
	sourceP4: PerforceContext	// source server: describe the source change
	targetP4: PerforceContext	// target server: list files opened in the integration CL (same as sourceP4 on same-server edges)
	logger: ContextualLogger
	sourceCl: number		// the source change being integrated
	targetWorkspace: string		// client the integration CL is open in
	targetCl: number		// pending integration CL on the target
	mode: string			// changelistFilter.mode
	parameters: string[]
	maxFiles: number		// cap for the bounded source describe (populate-CL guard)
}

export class ChangelistFilter {

	// Pre-integration filters (the default) run in nodebot before any integration, keyed on the
	// change author. A submit-phase filter instead runs in edgebot after integrate has opened the
	// files, so it can compare the integrated result against the source (see shouldFilterAtSubmit).
	static readonly submitPhase: boolean = false

	// Submit-phase entry point. Called only when submitPhase is true, from edgebot just before the
	// approval/submit gate. Base returns 'allow' (submit as normal). Overriding filters map the
	// change to allow / approve / block / skip according to ctx.mode.
	static async shouldFilterAtSubmit(_ctx: SubmitFilterContext): Promise<ChangelistFilterResult> {
		return { result: 'allow' }
	}

	// Edge-independent authorization check: is `user` allowed by these `parameters`? Returns a
	// tri-state so a filter can report 'unknown' when it lacks the context to decide (rather than
	// a false 'nonmember'). This is the single place the membership rule lives. Approvals call it
	// directly; the changelistFilter edge path routes through it via shouldFilter below.
	static async isMember(_user: string, _parameters: string[], _ctx: FilterContext): Promise<Membership> {
		return 'nonmember'
	}

	static notMemberMessage(user: string, _parameters: string[]): string {
		return `${user} not authorized`
	}

	// Edge-independent validation of the filter parameters. Returns [errors, warnings].
	static async validateParameters(_parameters: string[], _ctx: FilterContext, _isPreviewing: boolean): Promise<[string[],string[]]> {
		return [[],[]]
	}

	// Human-readable description of who this filter authorizes
	static describe(parameters: string[]) : string {
		return `filter '${parameters.join(', ')}'`
	}

	// Edge adapter for the changelistFilter path: pull the author + target server from the
	// edge/action, delegate to isMember, and map membership to allow / skip / block.
	static async shouldFilter(info: ChangeInfo, action: MergeAction, edgeProperties: EdgeOptions, logger: ContextualLogger) : Promise<ChangelistFilterResult> {
		const authorizedUser = info.userRequest === 'edge-reconsider' ? (info.owner || info.author) : info.author
		const parameters = edgeProperties.changelistFilter!.parameters
		const p4 = PerforceContext.getServerContext(logger, action.branch.config.streamServer)
		// On the edge path only a definite 'member' allows; 'nonmember' and 'unknown' both fail
		// (a filter that can't decide for the change author must not silently let it through).
		if (await this.isMember(authorizedUser, parameters, { p4, logger }) === 'member') {
			return { result: 'allow' }
		}
		if (edgeProperties.changelistFilter?.mode === 'AllowOrBlock') {
			return { result: 'block', message: this.notMemberMessage(authorizedUser, parameters) }
		}
		return { result: 'skip' }
	}

	// Edge adapter for config validation: resolve the target server, delegate to validateParameters.
	static async validate(branches: NodeOptions[], edge: EdgeProperties, isPreviewing: boolean, logger: ContextualLogger) : Promise<[string[],string[]]> {
		const edgeToUpper = edge.to.toUpperCase()
		const toBranch = branches.filter(branch => branch.name?.toUpperCase() === edgeToUpper)[0]
		const p4 = PerforceContext.getServerContext(logger, toBranch && toBranch.streamServer)
		return this.validateParameters(edge.changelistFilter!.parameters, { p4, logger }, isPreviewing)
	}
}

export const changelistFilters = new Map<string, typeof ChangelistFilter>()

// Membership of a filter used as an access list (an approverFilter). No filter means
// the edge has not opted in, so nobody is a member.
// Calls the filter's edge-independent isMember. Fails closed (nonmember) on any error.
export async function filterMembership(who: string, filterConfig: { name: string, parameters: string[] } | undefined,
	makeContext: () => FilterContext, logger: ContextualLogger, label: string): Promise<Membership> {
	if (!filterConfig) {
		return 'nonmember'
	}

	// Constrain the filter name to a safe module name before the dynamic import
	// (config is trusted, but this keeps a stray value from probing arbitrary paths).
	if (!/^[a-z0-9_]+$/i.test(filterConfig.name)) {
		logger.warn(`Invalid ${label} filter name '${filterConfig.name}'; denying ${who}`)
		return 'nonmember'
	}

	try {
		await import(`./changelistfilters/${filterConfig.name}.js`)
		const filter = changelistFilters.get(filterConfig.name)
		if (!filter) {
			logger.warn(`${label} filter '${filterConfig.name}' not found; denying ${who}`)
			return 'nonmember'
		}
		return await filter.isMember(who, filterConfig.parameters, makeContext())
	}
	catch (err) {
		logger.warn(sanitizeError(`${label} filter '${filterConfig.name}' error; denying ${who}: ${err}`))
		return 'nonmember'
	}
}

/**

Algorithm:
	For each command
		* find all routes (skip some non-viable ones, like initial skip)
		* if none, error, listing reasons for discounting non-viable routes
		* otherwise add complete command list (including flags) to the further merges list of each target branch
			that is the first step of a route

	So we have a set of branches that are the first hop for routes relevant to a particular other bot
 */

type OtherBotInfo = {
	firstHopBranches: Set<Branch>
	commands: string[]
}

/** Whether `name` is a macro anywhere in the bot: bot-wide or on any of its nodes. */
function isMacroInBot(branchGraph: BranchGraphInterface, name: string) {
	return !!getMacro(branchGraph.config.macros, name) || branchGraph.branches.some(branch =>
		!!branch.macros && Object.keys(branch.macros).some(key => key.toLowerCase() === name.toLowerCase()))
}

/** Whether any route out of `firstHop` uses one of `bot`'s edges, avoiding `excluded`. */
function leadsIntoBot(ubergraph: GraphAPI, firstHop: Node, bot: BotName, excluded: Node[]) {
	const seen = new Set<Node>([...excluded, firstHop])
	const pending = [firstHop]
	while (pending.length > 0) {
		for (const edge of ubergraph.graph.getEdgesBySource(pending.pop()!)) {
			if (edge.bot === bot) {
				return true
			}
			if (!seen.has(edge.target)) {
				seen.add(edge.target)
				pending.push(edge.target)
			}
		}
	}
	return false
}

export function processOtherBotTargets(
	parsedLines: DescriptionParser,
	sourceBranch: Branch,
	ubergraph: GraphAPI,
	actions: Readonly<Readonly<MergeAction>[]>,
	errors: string[]
	) {

	const ensureNode = (bot: BotName, branch: Branch) => {
		const node = ubergraph.getNode(makeTargetName(bot, branch.upperName))

		if (!node) {
			throw new Error(`Node look-up in ubergraph failed for '${bot}:${branch.upperName}'`)
		}
		return node
	}

	const otherBotInfo = new Map<BotName, OtherBotInfo>()
	const botInfo = (bg: BranchGraphInterface) => {
		const key = bg.botname as BotName
		let info = otherBotInfo.get(key)
		if (!info) {
			info = {
				firstHopBranches: new Set<Branch>(),
				commands: []
			}
			otherBotInfo.set(key, info)
		}
		return info
	}

	const sourceBotName = sourceBranch.parent.botname as BotName

	// calculate skip set first time we need it
	let skipNodes: Node[] | null = null
	const getSkipNodes = () => {
		if (!skipNodes) {
			// would ideally add all non-forced edges that aren't explicit targets
			skipNodes = actions
				.filter(action => action.mergeMode === 'skip')
				.map(action => ensureNode(sourceBotName, action.branch))
		}
		return skipNodes
	}

	for (const token of parsedLines.otherBotArguments) {
		const targetBranchGraph = ubergraph.getBranchGraph(token.bot.toUpperCase() as BotName)
		if (!targetBranchGraph) {
			if (!ignoreUnknownTargetsFor(sourceBranch)) {
				errors.push(`Bot '${token.bot}' not found in ubergraph`)
			}
			continue
		}

		const targetBotName = targetBranchGraph.botname as BotName

		const arg = token.param
		if (isFlag(arg)) {
			// no further checking for flags
			botInfo(targetBranchGraph).commands.push(arg)
			continue
		}

		const target = '!-~'.indexOf(arg[0]) < 0 ? arg : arg.substring(1)
		const branch = targetBranchGraph.getBranch(target)
		// the whole name, as the target bot looks it up: '-X' is not macro X, but can be a macro itself
		if (!branch && isMacroInBot(targetBranchGraph, arg)) {
			// A macro is the target bot's to expand: pass it on, as written, along every merge that
			// leads into that bot. Checking it, including whether it is defined on the node it
			// reaches, is left to that bot.
			const excluded = [ensureNode(sourceBotName, sourceBranch), ...getSkipNodes()]
			for (const action of actions) {
				if (action.mergeMode !== 'skip' &&
				    leadsIntoBot(ubergraph, ensureNode(sourceBotName, action.branch), targetBotName, excluded)) {
					botInfo(targetBranchGraph).firstHopBranches.add(action.branch)
				}
			}
			botInfo(targetBranchGraph).commands.push(arg)
			continue
		}

		if (!branch) {
			if (!ignoreUnknownTargetsFor(sourceBranch) &&
			    targetBranchGraph.config.branchNamesToIgnore.indexOf(target.toUpperCase()) < 0 &&
			    nodeBranchNamesToIgnore(sourceBranch).indexOf(target.toUpperCase()) < 0) {
				errors.push(`Branch '${target}' not found in ${token.bot}`)
			}
			continue
		}

		const sourceNode = ensureNode(sourceBotName, sourceBranch)
		const targetNode = ensureNode(targetBotName, branch)

		if (sourceNode === targetNode) {
			// ignore accidental self reference: not sure if this can happen legitimately (maybe try making stricter later)
			continue
		}

		const routes = ubergraph.findAllRoutesBetween(sourceNode, targetNode, [], new Set(getSkipNodes()))
		if (routes.length === 0)
		{
			//errors.push(`No route between '${sourceNode.debugName}' and '${targetNode.debugName}'`)
			continue
		}

		for (const route of routes) {
			if (route.length === 0) {
				throw new Error('empty route!')
			}

			// if first edge is outside of bot, ignore (the other bot will pick this up)
			if (route[0].bot !== sourceBotName) {
				continue
			}

			// check if route uses the target bot
			// mostly this just means at least the last edge should belong to the target bot
			let relevant = false
			for (const edge of route) {
				if (edge.bot === targetBotName) {
					relevant = true
					break
				}
			}

			if (!relevant) {
				continue
			}

			const firstBranchOnRoute = sourceBranch.parent.getBranch(route[0].targetName)
			if (!firstBranchOnRoute) {
				throw new Error(`Can't find branch ${route[0].target.debugName} (${route[0].targetName}) from ubergraph`)
			}

			botInfo(targetBranchGraph).firstHopBranches.add(firstBranchOnRoute)
		}
		botInfo(targetBranchGraph).commands.push(arg)
	}

	if (errors.length > 0 || otherBotInfo.size === 0) {
		return
	}

	// no more errors after this point: add or do not add.
	// (we allow some non-viable routes for simplicity: if we want to catch them, do so above)

	for (const [botName, info] of otherBotInfo) {
		for (const firstHop of info.firstHopBranches) {
			for (const action of actions) {
				if (action.branch === firstHop) {
					// slight hack here: mergemode is always normal and branchName is all the original commands/flags unaltered
					action.furtherMerges.push({branchName: info.commands.join(' '), mergeMode: 'normal', otherBot: botName})
				}
			}
		}
	}
}

class RequestedIntegrations {

	readonly flags = new Set<ChangeFlag>()
	integrations: [string, MergeMode][] = []

	parse(commandArguments: Readonly<string[]>, cl: number, logger: ContextualLogger) {
		for (const arg of commandArguments) {
			const argLower = arg.toLowerCase()

			// check for 'ignore' and remap to #ignore flag
			if (ALLOWED_RAW_FLAGS.indexOf(argLower) >= 0)
			{
				this.flags.add(FLAGMAP[argLower]);
				continue;
			}

			const firstChar = arg[0]

			// see if this has a modifier
			switch (firstChar)
			{
			default:
				this.integrations.push([arg, 'normal'])
				break
			
			case '!':
				this.integrations.push([arg.substring(1), 'null'])
				break;

			case '-':
				this.integrations.push([arg.substring(1), 'skip'])
				break

			case '~':
				this.integrations.push([arg.substring(1), 'manual'])
				break

			case '$':
			case '#':
				// set the flag and continue the loop
				// own keys only, as for macros
				const flagname = Object.prototype.hasOwnProperty.call(FLAGMAP, argLower.substring(1))
					? FLAGMAP[argLower.substring(1)] : undefined
				if (flagname) {
					this.flags.add(flagname)
				}
				else {
					logger.warn(`Ignoring unknown flag "${arg}" in CL#${cl}`)
				}
				break
			}
		}

	}
}

type ComputeTargetsResult =
	{ computeResult:
	  { merges: Map<Branch, Branch[]> | null
	  , flags: Set<ChangeFlag>
	  , targets: Map<Branch, MergeMode>
	  } | null
	, errors: string[] 
	}

function computeTargetsImpl(
	sourceBranch: Branch, 
	ubergraph: GraphAPI,
	cl: number,
	commandArguments: Readonly<string[]>,
	defaultTargets: Readonly<string[]>, 
	logger: ContextualLogger
): ComputeTargetsResult {

	// list of branch names and merge mode (default targets first, so merge mode gets overwritten if added explicitly)

	const ri = new RequestedIntegrations
	ri.parse(commandArguments, cl, logger)

	if (ri.flags.has('null')) {
		for (const branchName of sourceBranch.forceFlowTo) {
			ri.integrations.push([branchName, 'null'])
		}
	}

	const branchGraph = sourceBranch.parent
	const nodeNamesToIgnore = nodeBranchNamesToIgnore(sourceBranch)
	const requestedMergesArray = [
		...defaultTargets.map(name => [name, 'normal'] as [string, MergeMode]),
		...ri.integrations.filter(([name, _]) => {
			if (ignoreUnknownTargetsFor(sourceBranch) && !branchGraph.getBranch(name)) {
				return false
			}
			const upperName = name.toUpperCase()
			if (branchGraph.config.branchNamesToIgnore.indexOf(upperName) >= 0
				|| nodeNamesToIgnore.indexOf(upperName) >= 0) {
				return false
			}
			return true
		})
	]

	// compute the targets map
	const skipBranches = new Set<Branch>()
	const targets = new Map<Branch, MergeMode>()
	const errors: string[] = []

	// process parsed targets
	for (const [targetName, mergeMode] of requestedMergesArray) {
		// make sure the target exists
		const targetBranch = branchGraph.getBranch(targetName)
		if (!targetBranch) {
			errors.push(`Unable to find branch "${targetName}"`)
			continue
		}

		if (targetBranch === sourceBranch) {
			// ignore merge to self to prevent indirect target loops
			continue
		}

		if (mergeMode === 'skip') {
			skipBranches.add(targetBranch)
		}

// note: this allows multiple mentions of same branch, with flag of last mention taking priority. Could be an error instead
		targets.set(targetBranch, mergeMode)
	}

	const botname = sourceBranch.parent.botname as BotName

	const sourceNode = ubergraph.getNode(makeTargetName(botname, sourceBranch.upperName))
	if (!sourceNode) {
		throw new Error(`Source node ${sourceBranch.upperName} not found in ubergraph`)
	}

// note: this allows multiple mentions of same branch, with flag of last mention taking priority. Could be an error instead
	const requestedMerges = new Map<string, MergeMode>(requestedMergesArray)

	const requestedTargets = new Map<Node, MergeMode>()
	for (const [targetName, mergeMode] of requestedMerges) {
		const node = ubergraph.getNode(makeTargetName(botname, targetName))
		if (node) {
			if (node !== sourceNode) {
				requestedTargets.set(node, mergeMode)
			}
		}
		else {
			errors.push(`Target node ${targetName} not found in ubergraph`)
		}
	}

	if (errors.length > 0) {
		return { computeResult: null, errors }
	}

	const {status, integrations, unreachable} = ubergraph.computeImplicitTargets(sourceNode, requestedTargets, [botname])

	// send errors if we had any
	if (status !== 'succeeded') {
		const nodeDisplayName = (node: Node) => {
			const colon = node.debugName.indexOf(':')
			if (colon >= 0) {
				const branch = branchGraph.getBranch(node.debugName.slice(colon + 1))
				if (branch) {
					return branch.displayName
				}
			}
			return node.debugName
		}
		const sourceDisplay = sourceBranch.displayName
		const errors = unreachable ? unreachable.map((node: Node) =>
					`Branch '${nodeDisplayName(node)}' is not reachable from '${sourceDisplay}'`) : ['need more info!']

		return { computeResult: null, errors }
	}

	// report targets
	if (!integrations || integrations.size === 0) {
		return {computeResult: null, errors: []}
	}

	// handle multiple routes to skip targets
	//	
	const skipTargets: Branch[] = [...requestedMerges]
		.filter(([_, mergeMode]) => mergeMode === 'skip')
		.map(([branchName, _]) => branchGraph.getBranch(branchName)!)

	// handle multiple routes to manual targets
	const manualTargets: Branch[] = [...requestedMerges]
		.filter(([_, mergeMode]) => mergeMode === 'manual')
		.map(([branchName, _]) => branchGraph.getBranch(branchName)!)
		.filter(Boolean)

	const merges = new Map<Branch, Branch[]>()
	for (const [initialEdge, furtherEdges] of integrations) {

		const edgeTargetBranch = (e: Edge) => {
			const branch = branchGraph.getBranch(e.targetName)
			if (!branch) {
				throw new Error('Unknown branch ' + e.targetName)
			}
			return branch
		}

		const targetBranch = edgeTargetBranch(initialEdge)
		const furtherEdgeBranches = furtherEdges.map(edgeTargetBranch)
		for (const skipTarget of skipTargets) {
			// If the skip target is reachable via force-flow from any branch on
			// this integration path, add it to the onward edges explicitly so the
			// skip is honored. Otherwise force-flow would push the integration
			// through to the skip target without the user's -Branch directive
			// being applied.
			const forcingBranches = [...furtherEdgeBranches, targetBranch]
				.filter(b => (b.forcedDownstream || [])
					.map(name => branchGraph.getBranch(name))
					.indexOf(skipTarget) >= 0)

			if (furtherEdgeBranches.indexOf(skipTarget) < 0 && forcingBranches.length > 0) {
				logger.info(`adding skip of ${skipTarget.name} to onward integrations for ` +
					`${initialEdge.source.debugName}->${initialEdge.target.debugName} ` +
					`because ${skipTarget.name} is in the forced-downstream of ` +
					forcingBranches.map(b => b.name).join(', '))
				furtherEdgeBranches.push(skipTarget)
			}
		}
		for (const manualTarget of manualTargets) {
			if (furtherEdgeBranches.indexOf(manualTarget) < 0
				&&
				[...furtherEdgeBranches, targetBranch]
					.map(b => b.forcedDownstream)
					.filter(ds => (ds || []).map(b => branchGraph.getBranch(b)).indexOf(manualTarget) >= 0)
					.length > 0
				) {
				furtherEdgeBranches.push(manualTarget)
			}
		}
		merges.set(targetBranch, furtherEdgeBranches)
	}

	return {computeResult: {merges, targets, flags: ri.flags}, errors}
}


export function computeTargets(
	sourceBranch: Readonly<Branch>,
	ubergraph: GraphAPI,
	cl: number,
	info: TargetInfo,
	commandArguments: Readonly<string[]>,
	defaultTargets: Readonly<string[]>,
	logger: ContextualLogger,
	optTargetBranch?: Branch | null
) : [MergeAction[], Set<ChangeFlag>] | null {
	const { computeResult, errors } = computeTargetsImpl(sourceBranch, ubergraph, cl, commandArguments, defaultTargets, logger)

	if (errors.length > 0) {
		info.errors = errors
		return null
	}

	if (!computeResult) {
		return null
	}

	let { merges, flags, targets } = computeResult
	if (!merges) {
		// shouldn't get here - there will have been errors
		return null
	}

	// Now that all targets from original changelist description are computed, compare to requested target branch, if applicable
	if (optTargetBranch) {
		// Ensure optTargetBranch is a (possibly indirect) target of this change
		if (!merges.has(optTargetBranch)) {
			errors.push(`Requested target branch ${optTargetBranch.name} not a valid target for this changelist`)
		}
		// Ensure we provide informative error around requesting to remerge when it should be null or skipped (though we shouldn't get in this state)
		else {
			const targetMergeMode = targets.get(optTargetBranch) || 'normal'
			if (targetMergeMode === 'null' || targetMergeMode === 'skip') {
				errors.push(`Invalid request to merge to ${optTargetBranch.name}: Changelist originally specified '${targetMergeMode}' merge for this branch`)
			}
			else {
				// Success!
				// Override targets with ONLY optTargetBranch
				merges = new Map([[optTargetBranch, merges.get(optTargetBranch)!]])
			}
		}
	}

	// compute final merge modes of all targets
	let mergeActions: MergeAction[] = []
	const allDownstream = new Set<Branch>()

	for (const [direct, indirectTargets] of merges.entries()) {
		const mergeMode : MergeMode = targets.get(direct) || (flags.has('manual') ? 'manual' : 'normal')
		if (mergeMode === 'skip') {
			continue
		}
		allDownstream.add(direct)

		const furtherMerges: Target[] = []
		for (const branch of indirectTargets) {
			furtherMerges.push({branchName: branch.name, mergeMode: targets.get(branch) || 'normal'})
			allDownstream.add(branch)
		}

		mergeActions.push({branch: direct, mergeMode, furtherMerges, flags: new Set(flags)})
	}

	// If forceStompChanges, add the target as a stomp if it isn't a flagged target
	if (info.forceStompChanges) {
		mergeActions = mergeActions
			.filter(action => action.mergeMode === 'normal')
			.map(action => ({...action, mergeMode: 'clobber'}))
	}

	const branchGraph = sourceBranch.parent

	// add indirect forced branches to allDownstream
	for (const branch of [...allDownstream]) {
		branchGraph._computeReachableFrom(allDownstream, 'forceFlowTo', branch)
	}

	// send errors if we had any
	if (errors.length > 0) {
		info.errors = errors
	}

	// provide info on all targets that should eventually be merged too
	if (allDownstream && allDownstream.size !== 0) {
		info.allDownstream = [...allDownstream]
	}

	return [mergeActions, flags]
}

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('Targets')

	const defaultArgs = {
		isDefaultBot: true,
		graphBotName: 'test',
		cl: 1,
		aliasesUpper: [],
		macros: {'m': ['#robomerge X, Y'], 'otherbot': ['#robomerge[A] B']},
		logger,
		parser: null
	}

	let fails = 0
	let assertions = 0
	let testName = ''
	const assert = (b: boolean, msg: string, details: string[] = []) => {
		if (!b) {
			logger.error(`"${testName}" failed: ${colors.error(msg)}` + 
				(details || []).map(s => `\t${s}\n`).join(''))
			++fails
		}
		++assertions
	}

	const parserAssert = (parser: DescriptionParser,
							descLines: number, commands: number, otherBot: number, macros: number, errors: number,
							additional: boolean) => {
		assert(
			parser.descFinal.length === descLines &&
			parser.arguments.length === commands &&
			parser.otherBotArguments.length === otherBot &&
			parser.expandedMacros.length === macros &&
			parser.errors.length === errors &&
			additional, 'Counts mismatch:', [
				`descLines: got ${parser.descFinal.length}, expected ${descLines}`,
				`commands: got ${parser.arguments.length}, expected ${commands}`,
				`otherBot: got ${parser.otherBotArguments.length}, expected ${otherBot}`,
				`macros: got ${parser.expandedMacros.length}, expected ${macros}`,
				`errors: got ${parser.errors.length}, expected ${errors}`
			]
		)
	}

	(() => {
		testName = 'no commands'
		const parser = parseDescription('no command', defaultArgs)
		parserAssert(parser, 1, 0, 0, 0, 0, parser.descFinal[0] === 'no command')
	})();

	(() => {
		testName = 'multiple targets'
		const parser = parseDescription('#robomerge A\n#robomerge B', defaultArgs)
		parserAssert(parser, 0, 2, 0, 0, 0, true)
	})();

	(() => {
		testName = 'comma separated targets'
		const parser = parseDescription('#robomerge A, B', defaultArgs)
		parserAssert(parser, 0, 2, 0, 0, 0, true)
	})();

	(() => {
		testName = 'space separated targets'
		const parser = parseDescription('#robomerge A B', defaultArgs)
		parserAssert(parser, 0, 2, 0, 0, 0, true)
	})();

	(() => {
		testName = 'macro'
		const parser = parseDescription('#robomerge M', defaultArgs)
		parserAssert(parser, 0, 2, 0, 1, 0, true)
	})();

	(() => {
		testName = 'other bot'
		const parser = parseDescription('#robomerge[B] A', defaultArgs)
		parserAssert(parser, 0, 0, 1, 0, 0, true)
	})();

	(() => {
		testName = 'all bots'
		const parser = parseDescription('#robomerge[ALL] A', defaultArgs)
		parserAssert(parser, 0, 1, 0, 0, 0, true)
	})();

	(() => {
		testName = 'other bot macro'
		const parser = parseDescription('#robomerge otherbot', defaultArgs)
		parserAssert(parser, 0, 0, 1, 1, 0, true)
	})();

	(() => {
		testName = 'unknown tag'
		const parser = parseDescription('#unknown blah', defaultArgs)
		parserAssert(parser, 1, 0, 0, 0, 0, parser.descFinal[0] === '#unknown blah')
	})();

	(() => {
		testName = 'sanitize known tag'
		const parser = parseDescription('#fyi blah', defaultArgs)
		assert(parser.descFinal.length === 1 &&
			parser.descFinal[0].indexOf('#') < 0 && parser.descFinal[0].toLowerCase().indexOf('fyi') >= 0,
			'known tag sanitized')
	})();

	(() => {
		testName = 'sanitize swarm tag'
		const parser = parseDescription('#review-123 blah', defaultArgs)
		assert(parser.descFinal.length === 1 &&
			parser.descFinal[0].indexOf('#') < 0 && parser.descFinal[0].toLowerCase().indexOf('blah') >= 0,
			'swarm tag sanitized')
	})();

	await import('./changelistparsers/customtestparser.js');
	(() => {
		testName = 'custom parser '
		const parser = parseDescription('roger.rabbit\nRemaining description\nto be parsed', {...defaultArgs, parser: 'testcustomparser'})
		assert(parser.authorTag === 'roger.rabbit', 'author parsed')
		assert(parser.descFinal.length === 2, 'description parsed')
	})();

	// Typos in the #ROBOMERGE prefix itself -- must be flagged as syntax errors so they don't
	// silently pass through. Each case below would, without the Damerau-Levenshtein check in
	// tokenizeLine, slip past the existing "starts with ROBOMERGE" filter and be treated as
	// ordinary description text.
	const expectTypoError = (input: string) => {
		const parser = parseDescription(input, defaultArgs)
		assert(parser.errors.length === 1, `${testName}: expected one error, got ${parser.errors.length}`,
			[`errors: ${JSON.stringify(parser.errors)}`])
	};

	(() => { testName = 'typo: transposition (ROBOMREGE)';      expectTypoError('#ROBOMREGE somebranch') })();
	(() => { testName = 'typo: missing first letter (OBOMERGE)';      expectTypoError('#OBOMERGE somebranch') })();
	(() => { testName = 'typo: missing middle letter (ROBOMRGE)'; expectTypoError('#ROBOMRGE somebranch') })();
	(() => { testName = 'typo: missing trailing letter (ROBOMERG)'; expectTypoError('#ROBOMERG somebranch') })();
	(() => { testName = 'typo: extra letter at start (PROBOMERGE)'; expectTypoError('#PROBOMERGE somebranch') })();
	(() => { testName = 'typo: extra letter in middle (ROBOMEERGE)'; expectTypoError('#ROBOMEERGE somebranch') })();
	(() => { testName = 'typo: extra letter at end (ROBOMERGER)'; expectTypoError('#ROBOMERGER somebranch') })();
	(() => { testName = 'typo: substitution in middle (ROBOXERGE)';  expectTypoError('#ROBOXERGE somebranch') })();
	(() => { testName = 'typo: typo with [bot] scope (ROBOMERG[bot1])'; expectTypoError('#ROBOMERG[bot1] somebranch') })();
	(() => { testName = 'typo: typo with -AUTHOR suffix (ROBOMERG-AUTHOR)'; expectTypoError('#ROBOMERG-AUTHOR alice') })();

	// Legitimate non-ROBOMERGE tags and ordinary text must NOT be flagged by the typo check.
	const expectNoError = (input: string) => {
		const parser = parseDescription(input, defaultArgs)
		assert(parser.errors.length === 0, `${testName}: expected zero errors, got ${parser.errors.length}`,
			[`errors: ${JSON.stringify(parser.errors)}`])
	};

	(() => { testName = 'legit: plain description text';    expectNoError('ordinary description with no directives') })();
	(() => { testName = 'legit: #FYI tag (neutered)';        expectNoError('#fyi look at this') })();
	(() => { testName = 'legit: #REVIEW-123 (swarm)';        expectNoError('#review-123 see swarm') })();
	(() => { testName = 'legit: #CODEREVIEW (neutered)';     expectNoError('#codereview foo') })();
	(() => { testName = 'legit: #unknown short tag';         expectNoError('#unknown blah') })();
	(() => { testName = 'legit: #TODO short tag';            expectNoError('#TODO fix this later') })();
	(() => { testName = 'legit: ROBOMERGE correct';          expectNoError('#robomerge main') })();
	(() => { testName = 'legit: ROBOMERGE-AUTHOR correct';   expectNoError('#robomerge-author alice') })();


	if (fails === 0) {
		logger.info(colors.info(`Targets tests succeeded (${assertions} assertions)`))
	}

	return fails
}