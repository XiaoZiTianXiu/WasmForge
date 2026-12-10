// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { setDifference, setIntersection } from '../common/helper'
import { PerforceContext } from '../common/perforce'
import { ContextualLogger } from '../common/logger'
import { changelistFilters, findMacroLoops, validateMacros } from './targets'

const jsonlint: any = require('jsonlint-mod')

const RESERVED_BRANCH_NAMES = ['NONE', 'DEFAULT', 'IGNORE', 'DEADEND', ''];

// per-project skip->Jira settings; see jira.ts
export interface JiraProjectConfig {
	templateIssue: string    // issue key whose fields are cloned, e.g. 'OPS-100'; the project ('OPS') is derived from it
	redoStatus?: string      // resting status when the skip is 'willredo'/programmatic (default 'To Do')
	notRelevantStatus?: string // resting status when the skip is 'notrelevant' (default 'Closed')
	setFixVersion?: boolean  // attach a fix version derived from the target stream (default true)
	fixVersionPattern?: string // regex; capture 1 (or full match) = fix version. '' = leaf as-is; set but no match (Main/dev) = no fix version
	assignSkipper?: boolean  // assign the ticket to the user who skipped (default true)
}

export interface BotConfig {
	defaultStreamDepot: string | null
	isDefaultBot: boolean
	noStreamAliases: boolean
	nagWhenBlocked: boolean | null
	nagSchedule: number[] | null
	nagAcknowledgedSchedule: number[] | null
	nagAcknowledgedLeeway: number | null
	changelistParser: string | null
	triager: string | null
	resolver: string | null
	checkIntervalSecs: number
	excludeAuthors: string[]
	excludeDescriptions: string[]
	emailOnBlockage: boolean
	visibility: string[] | string
	slackChannel: string
	reportToBuildHealth: boolean
	mirrorPath: string[]
	aliases: string[] // alternative names for the bot, first in list used for incognito mode
	badgeUrlOverride: string
	branchNamesToIgnore: string[]
	enableBackout: boolean
	ignoreUnknownTargets: boolean
	jiraOnSkip: boolean
	jira: JiraProjectConfig | null
	slowMergeNoRetrySeconds: number | null
	previousBot: string

	macros: { [name: string]: string[] }
}

const branchBasePrototype = {
	name: '',

	rootPath: '',
	uniqueBranch: false,
	isDefaultBot: false,
	emailOnBlockage: false, // if present, completely overrides BotConfig

	flowsTo: [''],
	forceFlowTo: [''],
	defaultFlow: [''],
	macros: {} as { [name: string]: string[] } | undefined,
	changelistParser: null as string | null,
	resolver: '' as string | null,
	triager: '' as string | null,
	nagWhenBlocked: false as boolean | null,
	nagSchedule: [] as number[] | null,
	nagAcknowledgedSchedule: [] as number[] | null,
	nagAcknowledgedLeeway: 0 as number | null,
	aliases: [''],
	badgeProject: '' as string | null,
}

export type BranchBase = typeof branchBasePrototype

export class IntegrationMethod {
	static NORMAL = 'normal'
	static SKIP_IF_UNCHANGED = 'skip-if-unchanged'

	static all() {
		const cls: any = IntegrationMethod
		return Object.getOwnPropertyNames(cls)

			.filter(x => typeof cls[x] === 'string' && cls[x] !== cls.name)
			.map(x => cls[x])
	}
}

export const DAYS_OF_THE_WEEK = ['sun', 'mon', 'tue', 'wed', 'thu', 'fri', 'sat']
type DayOfTheWeek = typeof DAYS_OF_THE_WEEK[number]

export type IntegrationWindowPane = {
	// if days not specified, daily
	daysOfTheWeek?: DayOfTheWeek[]
	startHourUTC: number
	durationHours: number
}


export const commonOptionFieldsPrototype = {
	lastGoodCLPath: 0 as string | number,
	waitingForCISLink: "",

	initialCL: 0,
	forcePause: false,

	disallowSkip: false,
	disallowShelfSubmit: false,
	incognitoMode: false,

	excludeAuthors: [] as string[], // if present, completely overrides BotConfig
	excludeDescriptions: [] as string[], // if present, completely overrides BotConfig

	// by default, specify when gate catch ups are allowed; can be inverted to disallow
	integrationWindow: [] as IntegrationWindowPane[],
	invertIntegrationWindow: false,

	// how slow a failed merge has to be before the edge blocks with no retry timer. 0 means always retry.
	slowMergeNoRetrySeconds: 0,
}

export type CommonOptionFields = typeof commonOptionFieldsPrototype

const nodeOptionFieldsPrototype = {
	...branchBasePrototype,
	...commonOptionFieldsPrototype,

	disabled: false,
	forceAll: false,
	previousNames: [''],
	previousBot: '',
	blockAssetFlow: [''],
	blockAssetReconsider: [''],
	graphFilteredEdges: [''],
	disallowDeadend: false,
	enableBackout: true,
	ignoreUnknownTargets: false,
	branchNamesToIgnore: [] as string[], 

	streamServer: undefined as string | undefined,
	streamDepot: '',
	streamName: '',
	streamSubpath: '',
	uniqueBranch: false,

	graphNodeColor: '',
	displayName: '',

	additionalSlackChannelForBlockages: '',
	postMessagesToAdditionalChannelOnly: false,
	ignoreBranchspecs: false,

	badgeUrlOverride: '',
}

const nodeOptionFieldNames: ReadonlySet<string> = new Set(Object.keys(nodeOptionFieldsPrototype));

type NodeOptionFields = typeof nodeOptionFieldsPrototype

// will eventually have all properties listed on wiki
const edgeOptionFieldsPrototype = {
	...commonOptionFieldsPrototype,

	branchspec: '',
	additionalSlackChannel: '',
	postOnlyToAdditionalChannel: false,

	previousBot: '',

	resolver: '',
	triager: '',

	nagSchedule: [],
	nagAcknowledgedSchedule: [],
	nagAcknowledgedLeeway: 0,
	nagWhenBlocked: true,

	terminal: false, // changes go along terminal edges but no further
	integrationMethod: 'normal',

	implicitCommands: [''],

	ignoreInCycleDetection: false,

	// if set, still generate workspace but use this name
	workspaceNameOverride: '',

	approval: {
		description: '',
		channelId: '',
		block: true
	} as ApprovalOptions,

	changelistFilter: {
		name: '',
		mode: '',
		parameters: []
	},
}

const edgeOptionFieldNames: ReadonlySet<string> = new Set(Object.keys(edgeOptionFieldsPrototype));

// A key beginning with '_' is treated as a comment and ignored by unknown-key
// validation at every level of the schema (bot, node, edge).
const isCommentKey = (key: string) => key.startsWith('_')

type EdgeOptionFields = typeof edgeOptionFieldsPrototype
export type ApprovalOptions = {
	description: string
	channelId: string
	block: boolean
	approverFilter?: { name: string, parameters: string[] }
}

const FILTER_MODES = ['AllowOrApprove', 'AllowOrBlock', 'AllowOrSkip'] as const
export type FilterModeType = typeof FILTER_MODES[number]

function toFilterMode(value: string): FilterModeType {
  if ((FILTER_MODES as readonly string[]).includes(value)) {
    return value as FilterModeType;
  }
  throw new Error(`Invalid group member type: ${value}`);
}

export type FilterOptions = {
	name: string,
	mode: FilterModeType,
	parameters: string[]
}

export type NodeOptions = Partial<NodeOptionFields>
export type EdgeOptions = Partial<EdgeOptionFields>

export type EdgeProperties = EdgeOptions & {
	from: string
	to: string
}

export interface BranchSpecDefinition {
	from: string
	to: string
	name: string
}

export interface BranchGraphDefinition {
	branches: NodeOptions[]
	branchspecs?: BranchSpecDefinition[] 
	edges?: EdgeProperties[]
}

// for now, just validate branch file data, somewhat duplicating BranchGraph code
// eventually, switch branch map to using a separate class defined here for the branch definitions


async function validateCommonOptions(logger: ContextualLogger, options: Partial<CommonOptionFields>, isPreviewing?: boolean) {
	const errors: string[] = []
	const warnings: string[] = []
	if (options.integrationWindow) {
		for (const pane of options.integrationWindow) {
			if (pane.daysOfTheWeek) {
				for (let index = 0; index < pane.daysOfTheWeek.length; ++index) { 
					const dayStr = pane.daysOfTheWeek[index]
					const day = dayStr.slice(0, 3).toLowerCase()
					if (DAYS_OF_THE_WEEK.indexOf(day) < 0) {
						errors.push(`Unknown day of the week ${dayStr}`)
					}
					pane.daysOfTheWeek[index] = day as DayOfTheWeek
				}
			}
		}
	}
	if (typeof(options.lastGoodCLPath) === 'string') {
		const fstat = await PerforceContext.getServerContext(logger).fstat(null, options.lastGoodCLPath, {quiet: true})
		if (fstat.length == 0) {
			if (isPreviewing) {
				warnings.push(`Unable to find lastGoodCLPath ${options.lastGoodCLPath}`)
			} else {
				errors.push(`Unable to find lastGoodCLPath ${options.lastGoodCLPath}`)
			}
		}
	}
	return {errors, warnings}
}


interface ParseResult {
	branchGraphDef: BranchGraphDefinition | null
	config: BotConfig
	validationErrors: string[],
	validationWarnings: string[]
}

export type StreamResult = {
	depot: string
	rootPath?: string
	stream?: string
}

/** expects either rootPath or all the other optional arguments */
export function calculateStream(nodeOrStreamName: string, rootPath?: string | null, depot?: string | null, streamSubpath?: string | null) {
	if (!rootPath) {
		if (!depot) {
			throw new Error(`Missing rootPath and no streamDepot defined for branch ${nodeOrStreamName}.`)
		}
		const stream = `//${depot}/${nodeOrStreamName}`
		return {depot, stream, rootPath: stream + (streamSubpath || '/...')}
	}

	if (!rootPath.startsWith('//') || !rootPath.endsWith('/...')) {
		throw new Error(`Branch rootPath not in '//<something>/...'' format: ${rootPath}`)
	}

	const depotMatch = rootPath.match(new RegExp('//([^/]+)/'))
	if (!depotMatch || !depotMatch[1]) {
		throw new Error(`Cannot find depotname in ${rootPath}`)
	}
	return {depot: depotMatch[1]}
}

export class BranchDefs {
	static checkName(name: string) {
		if (!name.match(/^[-a-zA-Z0-9_\.]+$/))
			return `Names must be alphanumeric, dash, underscore or dot: '${name}'`

		for (const reserved of RESERVED_BRANCH_NAMES) {
			if (name.toUpperCase() === reserved) {
				return `'${name}' is a reserved branch name`
			}
		}
		return undefined
	}

	private static checkValidIntegrationMethod(validationErrors: string[], method: string, name: string) {
		if (IntegrationMethod.all().indexOf(method.toLowerCase()) === -1) {
			validationErrors.push(`Unknown integrationMethod '${method}' in '${name}'`)
		}
	}

	static async parseAndValidate(logger: ContextualLogger, branchSpecsText: string, isPreviewing: boolean = false, botname?: string): Promise<ParseResult> {
		const defaultConfigForWholeBot: BotConfig = {
			defaultStreamDepot: null,
			isDefaultBot: false,
			noStreamAliases: false,
			changelistParser: null,
			triager: null,
			resolver: null,
			nagSchedule: null,
			nagAcknowledgedSchedule: null,
			nagAcknowledgedLeeway: null,
			nagWhenBlocked: null,
			emailOnBlockage: true,
			checkIntervalSecs: 30.0,
			excludeAuthors: [],
			excludeDescriptions: [],
			visibility: ['fte'],
			slackChannel: '',
			reportToBuildHealth: false,
			mirrorPath: [],
			aliases: [],
			branchNamesToIgnore: [],
			enableBackout: true,
			ignoreUnknownTargets: false,
			jiraOnSkip: false,
			jira: null,
			slowMergeNoRetrySeconds: null,
			previousBot: '',
			macros: {},
			badgeUrlOverride: ''
		}

		let validationErrors: string[] = []
		let validationWarnings: string[] = []

		let branchGraphRaw: any
		try {
			branchGraphRaw = jsonlint.parse(branchSpecsText)

			if (!Array.isArray(branchGraphRaw.branches)) {
				throw new Error('expected "branches" array!')
			}
		}
		catch (err) {
			validationErrors.push(String(err))
			return {branchGraphDef: null, config: defaultConfigForWholeBot, validationErrors, validationWarnings}
		}

		if (branchGraphRaw.alias) {
			branchGraphRaw.aliases = [branchGraphRaw.alias, ...(branchGraphRaw.aliases || [])]
		}

		// copy config values
		for (let key of Object.keys(defaultConfigForWholeBot)) {
			let value = branchGraphRaw[key]
			if (value !== undefined) {
				if (key === 'macros') {
					// no inherited keys, so a macro can be called 'constructor'
					const macrosLower: {[name:string]: string[]} = Object.create(null)
					let valid = !!value && typeof value === 'object' && !Array.isArray(value)
					if (valid) {
						const macrosObj = value as any
						for (const name of Object.keys(macrosObj)) {
							const lines = macrosObj[name]
							if (!Array.isArray(lines) || lines.some((line: any) => typeof line !== 'string')) {
								valid = false
								break
							}
							macrosLower[name.toLowerCase()] = lines
						}
					}
					if (!valid) {
						validationErrors.push(`Invalid macro property: '${value}'`)
						return {branchGraphDef: null, config: defaultConfigForWholeBot, validationErrors, validationWarnings}
					}
					const macroLineErrors = validateMacros(macrosLower)
					if (macroLineErrors.length > 0) {
						validationErrors.push(...macroLineErrors)
						return {branchGraphDef: null, config: defaultConfigForWholeBot, validationErrors, validationWarnings}
					}
					value = macrosLower
				}
				(defaultConfigForWholeBot as any)[key] = value
			}
		}

		// Reject unrecognized top-level keys
		const knownTopLevelKeys = new Set<string>([
			...Object.keys(defaultConfigForWholeBot),
			'branches', 'edges', 'branchspecs', 'alias',
		])
		for (const key of Object.keys(branchGraphRaw)) {
			if (!isCommentKey(key) && !knownTopLevelKeys.has(key)) {
				validationErrors.push(`Unknown top-level property '${key}'`)
			}
		}

		const namesToIgnore = defaultConfigForWholeBot.branchNamesToIgnore.map(s => s.toUpperCase())
		defaultConfigForWholeBot.branchNamesToIgnore = namesToIgnore

		const names = new Map<string, string>()

		const branchGraph = branchGraphRaw as BranchGraphDefinition
		const branchesFromJSON = branchGraph.branches
		branchGraph.branches = []

		// Check for duplicate branch names
		await Promise.all(branchesFromJSON.map(async (def) => {
			if (!def.name) {
				validationErrors.push(`Unable to parse branch definition: ${JSON.stringify(def)}`)
				return
			}

			branchGraph.branches.push(def)

			const nameError = BranchDefs.checkName(def.name)
			if (nameError) {
				validationErrors.push(nameError)
				return
			}

			const upperName = def.name.toUpperCase()
			if (names.has(upperName)) {
				validationErrors.push(`Duplicate branch name '${upperName}'`)
			}
			else {
				names.set(upperName, upperName)
			}

			const streamResult = calculateStream(
				def.streamName || def.name,
				def.rootPath,
				def.streamDepot || defaultConfigForWholeBot.defaultStreamDepot,
				def.streamSubpath
			)

			if (streamResult.stream && !await PerforceContext.getServerContext(logger, def.streamServer).stream(streamResult.stream)) {
				if (isPreviewing) {
					validationWarnings.push(`Stream ${streamResult.stream} not found`)
				} else {
					validationErrors.push(`Stream ${streamResult.stream} not found`)
				}
			}
		}))

		// Check for duplicate aliases (and that branches/aliases are not in the ignore list)
		const addAlias = (upperBranchName: string, upperAlias: string) => {
			if (namesToIgnore.indexOf(upperBranchName) >= 0) {
				validationErrors.push(upperBranchName + ' branch is in branchNamesToIgnore')
			}

			if (namesToIgnore.indexOf(upperAlias) >= 0) {
				validationErrors.push(upperAlias + ' alias is in branchNamesToIgnore')
			}

			if (!upperAlias) {
				validationErrors.push(`Empty alias for '${upperBranchName}'`)
				return
			}

			const nameError = BranchDefs.checkName(upperAlias)
			if (nameError) {
				validationErrors.push(nameError)
				return
			}

			const existing = names.get(upperAlias)
			if (existing && existing !== upperBranchName) {
				validationErrors.push(`Duplicate alias '${upperAlias}' for '${existing}' and '${upperBranchName}'`)
			}
			else {
				names.set(upperAlias, upperBranchName)
			}
		}

		await Promise.all(branchGraph.branches.map(async (def) => {
			const upperName = def.name!.toUpperCase()
			if (def.aliases) {
				for (const alias of def.aliases) {
					addAlias(upperName, alias.toUpperCase())
				}
			}

			if (def.streamName && !def.streamSubpath && !defaultConfigForWholeBot.noStreamAliases) {
				addAlias(upperName, def.streamName.toUpperCase())
			}

			// check all properties are known (could make things case insensitive here)
			for (const keyName of Object.keys(def)) {
				if (!isCommentKey(keyName) && !nodeOptionFieldNames.has(keyName)) {
					validationErrors.push(`Unknown property '${keyName}' specified for node ${def.name}`)
				}
			}

			const results = await validateCommonOptions(logger, def, isPreviewing)
			validationErrors.push(...results.errors)
			validationWarnings.push(...results.warnings)
		}))

		// Validate previousNames (historical node names used to migrate persisted
		// state on rename)
		const previousNameOwners = new Map<string, string>()
		for (const def of branchGraph.branches) {
			const prevNames = def.previousNames
			if (!prevNames) {
				continue
			}
			if (!Array.isArray(prevNames)) {
				validationErrors.push(`'${def.name}'.previousNames is not an array`)
				continue
			}

			const upperName = def.name!.toUpperCase()
			for (const prevRaw of prevNames) {
				const prev = prevRaw.toUpperCase()

				const nameError = BranchDefs.checkName(prev)
				if (nameError) {
					validationErrors.push(`'${def.name}'.previousNames: ${nameError}`)
					continue
				}
				if (prev === upperName) {
					validationErrors.push(`'${def.name}' lists its own name in previousNames`)
					continue
				}
				if (names.has(prev)) {
					validationErrors.push(`previousName '${prev}' for '${def.name}' collides with an existing branch name or alias`)
					continue
				}
				const existingOwner = previousNameOwners.get(prev)
				if (existingOwner && existingOwner !== upperName) {
					validationErrors.push(`previousName '${prev}' claimed by both '${existingOwner}' and '${def.name}'`)
					continue
				}
				previousNameOwners.set(prev, upperName)
			}
		}

		// Validate previousBot (bot, node and edge): the bot that last owned this state. Not
		// an error without Mongo: a startup validationError takes the whole service down, so
		// the migration pass warns and skips instead. It may name one of this bot's aliases:
		// that is how a rename keeps the old name working, if the migrating person wants it.
		const botPreviousBot = defaultConfigForWholeBot.previousBot
		const checkPreviousBot = (previousBot: unknown, what: string) => {
			if (typeof previousBot !== 'string') {
				validationErrors.push(`${what}: previousBot must be a single bot name, not ${JSON.stringify(previousBot)}`)
				return
			}
			if (!previousBot.match(/^[-a-zA-Z0-9_\.]+$/)) {
				validationErrors.push(`${what}: previousBot '${previousBot}' must be alphanumeric, dash, underscore or dot`)
			}
		}

		if (botPreviousBot) {
			checkPreviousBot(botPreviousBot, 'Bot')
		}
		for (const def of branchGraph.branches) {
			if (def.previousBot) {
				checkPreviousBot(def.previousBot, `'${def.name}'`)
			}
		}

		// Check edge properties
		if (branchGraph.edges) {
			await Promise.all(branchGraph.edges.map(async (edge) => {
				if (!names.get(edge.from.toUpperCase())) {
					validationErrors.push('Unrecognised source node in edge property ' + edge.from)
				}
				if (!names.get(edge.to.toUpperCase())) {
					validationErrors.push('Unrecognised target node in edge property ' + edge.to)
				}

				// check all properties are known (could make things case insensitive here)
				for (const keyName of Object.keys(edge)) {
					if (keyName !== 'from' && keyName !== 'to' && !isCommentKey(keyName) && !edgeOptionFieldNames.has(keyName)) {
						throw new Error(`Unknown property '${keyName}' specified for edge ${edge.from}->${edge.to}`)
					}
				}

				if (edge.previousBot) {
					checkPreviousBot(edge.previousBot, `Edge ${edge.from}->${edge.to}`)
				}

				// Validate a filter used as an access list with the filter's edge-independent
				// validateParameters (no synthetic edge needed).
				const validateMemberFilter = async (memberFilter: { name: string, parameters: string[] }, option: string, label: string) => {
					// Constrain the name to a safe module name before the dynamic import.
					if (!/^[a-z0-9_]+$/i.test(memberFilter.name)) {
						validationErrors.push(`Edge ${edge.from}->${edge.to} ${option} specifies invalid ${label.toLowerCase()} filter name '${memberFilter.name}'`)
						return
					}
					// A failed import means a genuinely unknown filter; keep that separate
					// from validateParameters() failures so real errors aren't mislabelled.
					let filter
					try {
						await import(`./changelistfilters/${memberFilter.name}.js`)
						filter = changelistFilters.get(memberFilter.name)
					}
					catch { /* handled by the !filter check below */ }

					if (!filter) {
						validationErrors.push(`Edge ${edge.from}->${edge.to} ${option} specifies unknown ${label.toLowerCase()} filter '${memberFilter.name}'`)
						return
					}
					try {
						const edgeToUpper = edge.to.toUpperCase()
						const toBranch = branchGraph.branches.filter(b => b.name?.toUpperCase() === edgeToUpper)[0]
						const p4 = PerforceContext.getServerContext(logger, toBranch && toBranch.streamServer)
						const [afErrors, afWarnings] = await filter.validateParameters(memberFilter.parameters, { p4, logger }, !!isPreviewing)
						afErrors.forEach(err => validationErrors.push(`${label} filter '${memberFilter.name}' for edge ${edge.from}->${edge.to}: ${err}`))
						afWarnings.forEach(warn => validationWarnings.push(`${label} filter '${memberFilter.name}' for edge ${edge.from}->${edge.to}: ${warn}`))
					}
					catch (err) {
						validationErrors.push(`${label} filter '${memberFilter.name}' for edge ${edge.from}->${edge.to} failed validation: ${(err as Error).message || err}`)
					}
				}

				if (edge.approval) {
					// should be replaced by generic handling of objects in the prototype
					if (!edge.approval.description || !edge.approval.channelId) {
						throw new Error(`Invalid approval settings for edge ${edge.from}->${edge.to}`)
					}

					if (edge.approval.approverFilter) {
						await validateMemberFilter(edge.approval.approverFilter, 'approval', 'Approver')
					}
				}

			if (edge.changelistFilter) {
				try {
					await import(`./changelistfilters/${edge.changelistFilter.name}.js`)
					const changelistFilter = changelistFilters.get(edge.changelistFilter.name)
					if (changelistFilter) {
						const [cfErrors, cfWarnings] = await changelistFilter.validate(branchGraph.branches, edge, isPreviewing, logger)
						cfErrors.forEach(err => validationErrors.push(`Custom filter '${edge.changelistFilter!.name}' for edge ${edge.from}->${edge.to}: ${err}`))
						cfWarnings.forEach(warn => validationWarnings.push(`Custom filter '${edge.changelistFilter!.name}' for edge ${edge.from}->${edge.to}: ${warn}`))
					}
					else {
						validationErrors.push(`Edge ${edge.from}->${edge.to} specifies custom filter '${edge.changelistFilter.name}' but it is not found after import`)
					}
					try {
						toFilterMode(edge.changelistFilter.mode)
					}
					catch {
						validationErrors.push(`Edge ${edge.from}->${edge.to} specifies invalid filter mode '${edge.changelistFilter.mode}'`)
					}
					if (edge.changelistFilter.mode === 'AllowOrApprove' && !edge.approval) {
						validationErrors.push(`Edge ${edge.from}->${edge.to} uses filter mode 'AllowOrApprove' but has no approval block`)
					}
				}
				catch (err) {
					validationErrors.push(`Edge ${edge.from}->${edge.to} specifies custom filter '${edge.changelistFilter.name}' but unable to import it: ${(err as Error).message || err}`)
				}
			}

			if (edge.integrationMethod) {
					BranchDefs.checkValidIntegrationMethod(validationErrors, edge.integrationMethod, `${edge.from}->${edge.to}`)
				}

				if (edge.branchspec) {
					// For a cross-server edge the branchspec lives on the target server, so
					// validate it there. Resolves to 'default' for same-server edges.
					const targetUpperName = names.get(edge.to.toUpperCase())
					const targetDef = branchGraph.branches.find(b => b.name!.toUpperCase() === targetUpperName)
					const branchspecServer = targetDef && targetDef.streamServer
					if (!await PerforceContext.getServerContext(logger, branchspecServer).branchExists(edge.branchspec)) {
						if (isPreviewing) {
							validationWarnings.push(`Branchspec ${edge.branchspec} does not exist.`)
						}
						else {
							validationErrors.push(`Branchspec ${edge.branchspec} does not exist.`)
						}
					}
				}

				const results = await validateCommonOptions(logger, edge, isPreviewing)
				validationErrors.push(...results.errors)
				validationWarnings.push(...results.warnings)
			}))
		}

		const validateBranchArray = function(arr: string[]|undefined, defName: string|undefined, propName: string): Set<string> {
			const uniqueValues = new Set<string>()
			if (arr) {
				if (!Array.isArray(arr)) {
					validationErrors.push(`'${defName}'.${propName} is not an array`)
				}
				else for (const to of arr) {
					const branchName = names.get(to.toUpperCase())
					if (branchName) {
						if (uniqueValues.has(branchName)) {
							validationErrors.push(`'${defName}'.${propName} has duplicate entries for '${to}'`)
						} else {
							uniqueValues.add(branchName)
						}
					}
					else {
						validationErrors.push(`'${defName}'.${propName} has unknown branch/alias '${to}'`)
					}
				}				
			}
			return uniqueValues
		}

		// Check flow
		for (const def of branchGraph.branches) {
			const flowsTo = validateBranchArray(def.flowsTo, def.name, 'flowsTo')

			const forceFlowsTo = validateBranchArray(def.forceFlowTo, def.name, 'forceFlowTo')
			const missingForceFlows = setDifference(forceFlowsTo, flowsTo)
			for (const missingFlow of missingForceFlows) {
				validationErrors.push(`'${def.name}' force flows but does not flow to '${missingFlow}'`)
			}

			const blockAssetFlow = validateBranchArray(def.blockAssetFlow, def.name, 'blockAssetFlow')
			const missingBlockAssetFlows = setDifference(blockAssetFlow, flowsTo)
			for (const missingFlow of missingBlockAssetFlows) {
				validationErrors.push(`'${def.name}' blocks assets but does not flow to '${missingFlow}'`)
			}

			const blockAssetReconsider = validateBranchArray(def.blockAssetReconsider, def.name, 'blockAssetReconsider')
			const missingBlockAssetReconsiders = setDifference(blockAssetReconsider, flowsTo)
			for (const missingFlow of missingBlockAssetReconsiders) {
				validationErrors.push(`'${def.name}' blocks asset reconsiders but does not flow to '${missingFlow}'`)
			}
			const overlappingBlockAssets = setIntersection(blockAssetReconsider, blockAssetFlow)
			for (const overlappingBlock of overlappingBlockAssets) {
				validationErrors.push(`'${def.name}' blocks asset reconsiders to '${overlappingBlock}' but already blocks all asset flow`)
			}

			const filteredEdges = validateBranchArray(def.graphFilteredEdges, def.name, 'graphFilteredEdges')
			const missingFilteredEdges = setDifference(filteredEdges, flowsTo)
			for (const missingFlow of missingFilteredEdges) {
				validationErrors.push(`'${def.name}' filters edges from the graph but does not flow to '${missingFlow}'`)
			}

			validateBranchArray(def.defaultFlow, def.name, 'defaultFlow')

			if (def.changelistParser) {
				try {
					await import(`./changelistparsers/${def.changelistParser}.js`)
				}
				catch {
					validationErrors.push(`'${def.name}' specifies custom parser '${def.changelistParser}' but unable to import it`)
				}
			}
		}

		// Check branchspecs for valid branches
		if (branchGraph.branchspecs) {
			await Promise.all(branchGraph.branchspecs.map(async (spec) => {
				let expectedFields = ['from', 'to', 'name']
				for (const [key, val] of Object.entries(spec)) {
					const efLength = expectedFields.length
					expectedFields = expectedFields.filter(f => f != key)
					if (efLength == expectedFields.length) {
						validationErrors.push('Unexpected branchspec property: ' + key)
					}
					if (typeof val !== 'string') {
						validationErrors.push(`Branchspec property ${key} is not a string`)
					}
				}

				if (expectedFields.length > 0) {
					validationErrors.push(`Branchspec missing field(s): ${expectedFields.join(', ')}`)
				}

				if (spec.from && !names.has(spec.from.toUpperCase())) {
					validationErrors.push(`From-Branch ${spec.from} not found in branchspec ${spec.name}`)
				}

				if (spec.to && !names.has(spec.to.toUpperCase())) {
					validationErrors.push(`To-Branch ${spec.to} not found in branchspec ${spec.name}`)
				}

				// A top-level branchspec is bidirectional, so it can't be used for a
				// cross-server pairing (one direction would need an unsupported reversed
				// cross-server transfer). Cross-server branchspecs must be one-directional
				// edge branchspecs instead.
				const fromUpper = spec.from && names.get(spec.from.toUpperCase())
				const toUpper = spec.to && names.get(spec.to.toUpperCase())
				const fromDef = branchGraph.branches.find(b => b.name!.toUpperCase() === fromUpper)
				const toDef = branchGraph.branches.find(b => b.name!.toUpperCase() === toUpper)

				if (fromDef && toDef && fromDef.streamServer !== toDef.streamServer) {
					validationErrors.push(`Branchspec ${spec.name} (${spec.from} -> ${spec.to}) crosses servers; cross-server branchspecs must be specified as one-directional edge branchspecs, not in the top-level branchspecs list.`)
				}
				else if (spec.name && !await PerforceContext.getServerContext(logger).branchExists(spec.name)) {
					if (isPreviewing) {
						validationWarnings.push(`Branchspec ${spec.name} does not exist.`)
					}
					else {
						validationErrors.push(`Branchspec ${spec.name} does not exist.`)
					}
				}
			}))
		}

		// node macros get the same checks as the bot's
		const nodesWithMacros: {name: string, macros: {[name: string]: string[]}}[] = []
		for (const def of branchGraph.branches) {
			const macros = def.macros as any
			if (macros === undefined) {
				continue
			}
			if (!macros || typeof macros !== 'object' || Array.isArray(macros) || Object.keys(macros).some(name =>
					!Array.isArray(macros[name]) || macros[name].some((line: any) => typeof line !== 'string'))) {
				validationErrors.push(`'${def.name}'.macros must map each macro name to a list of lines`)
				continue
			}
			validationErrors.push(...validateMacros(macros).map(error => `'${def.name}': ${error}`))
			nodesWithMacros.push({name: def.name!, macros})
		}

		// lines naming the bot itself only count as its own when the caller says who it is
		const ownBotNames = ['', 'ALL', ...defaultConfigForWholeBot.aliases.map(s => s.toUpperCase()),
			...(botname ? [botname.toUpperCase()] : [])]
		validationErrors.push(...findMacroLoops(defaultConfigForWholeBot.macros, nodesWithMacros, ownBotNames))

		if (validationErrors.length > 0) {
			console.log(validationErrors)
			return {branchGraphDef: null, config: defaultConfigForWholeBot, validationErrors, validationWarnings}
		}

		return {branchGraphDef: branchGraph, config: defaultConfigForWholeBot, validationErrors, validationWarnings}
	}
}
