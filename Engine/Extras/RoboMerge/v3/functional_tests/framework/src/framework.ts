// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path';
import { BranchState, EdgeState } from './BranchState';
import bent = require('bent')
import * as System from './system';
import { Change, Perforce, ResolveMode, VERBOSE } from './test-perforce';

// This must be kept in sync with dummyslackserver.ts
class DummyThread {
	CL!: number
	target!: string
	timestamp!: number
	messages!: string[] // the first message is the original post, the rest are replies
}

const getJson = bent('json')

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

// set to true when unshelving independent edge code
export const WORKSPACES_ROOT = process.env.WORKSPACES_ROOT || '/rm_tests/'
const ROBOMERGE_DOMAIN_NAME = process.env.ROBOMERGE_DOMAIN || 'robomerge_functtest'
export const ROBOMERGE_DOMAIN = `http://${ROBOMERGE_DOMAIN_NAME}:8877`
export const DUMMY_SLACK_DOMAIN = `http://${ROBOMERGE_DOMAIN_NAME}:8811`

// export const BOT_NAME = 'FUNCTIONALTEST'
export const OPERATION_URL_TEMPLATE = ROBOMERGE_DOMAIN + `/api/op/bot/<bot>/node/<node>/op/<op>`
export const EDGE_OPERATION_URL_TEMPLATE = ROBOMERGE_DOMAIN + `/api/op/bot/<bot>/node/<node>/edge/<edge>/op/<op>`
export const BRANCH_INFO_URL_TEMPLATE = ROBOMERGE_DOMAIN + `/api/bot/<bot>/branch/<branch>`

export const DEFAULT_BOT_SETTINGS = {
	defaultStreamDepot: 'depot',
	isDefaultBot: true,
	checkIntervalSecs: 1,
	noStreamAliases: true,
	excludeAuthors: ['buildmachine']
}

export async function getRootDataClient(p4: Perforce, ws: string,
		streamPath: string = '//RoboMergeData/Main', streamName: string = 'Main') {
	const client = new P4Client(p4, 'root', ws, WORKSPACES_ROOT + ws, streamPath, streamName)

	await Promise.all([
		client.create(P4Util.specForClient(client)),
		System.mkdir(client.root)
	])
	return client
}

process.on('unhandledRejection', async (err) => {
	if (err) {
		console.log(colors.error(err.toString()))
	}

	console.log(err)
	process.exit(1)
})

export class P4Client {
	// serverId pins the workspace to a specific p4d (commit or edge) via the ServerID
	// field on the client spec. Leave undefined for workspaces on the commit/default.
	constructor(private p4: Perforce, public user: string, public workspace: string,
		public root: string, public stream: string, public name: string,
		public serverId?: string) {
	}

	async create(spec: string) {
		await System.mkdir(WORKSPACES_ROOT + this.workspace)
		await this.p4.client(this.user, spec)
	}

	add(file: string, binary?: boolean) {
		return this.p4.add(this.user, this.workspace, Path.join(this.root, file), binary)
	}

	edit(file: string, opts?: string[]) {
		return this.p4.edit(this.user, this.workspace, Path.join(this.root, file), opts)
	}

	delete(file: string, opts?: string[]) {
		return this.p4.delete(this.user, this.workspace, Path.join(this.root, file), opts)
	}

	move(fromFile: string, toFile: string) {
		return this.p4.move(this.user, this.workspace,
			Path.join(this.root, fromFile), Path.join(this.root, toFile))
	}

	// submit default changelist
	submit(description: string): Promise<string>

	// submit specified pending changelist
	submit(cl: number): Promise<string>

	submit(arg: any) {
		return this.p4.submit(this.user, this.workspace, arg)
	}

	sync() {
		return this.p4.sync(this.user, this.workspace)
	}

	resolve(mode: ResolveMode, cl?: number) {
		return this.p4.resolve(this.user, this.workspace, mode, cl)
	}

	integrate(srcPath: string, dstPath: string, extraFlags?: string[]) {
		return this.p4.integrate(this.user, this.workspace, srcPath, dstPath, extraFlags)
	}

	changes(limit: number, pending?: boolean) {
		return this.p4.changes(this.workspace, this.stream, limit, pending)
	}

	print(file: string) {
		return this.p4.print(this.workspace, Path.join(this.root, file))
	}

	unshelve(cl: number) {
		return this.p4.unshelve(this.user, this.workspace, cl)
	}

	deleteShelved(cl: number) {
		return this.p4.deleteShelved(this.user, this.workspace, cl)
	}

	newChange(description: string) {
		return this.p4.newChange(this.user, this.workspace, description)
	}

	// a shelf made on an edge server is promoted, as production edges always do
	shelve(cl: number) {
		return this.p4.shelve(this.user, this.workspace, cl, !!this.serverId)
	}

	revert(cl: number) {
		return this.p4.revert(this.user, this.workspace, cl)
	}
}

export const BRANCHES_FILE = 'functionaltest.branchmap.json'

export type StreamType = 'mainline' | 'development' | 'release'

export type Stream = {
	name: string
	streamType: StreamType
	owner?: string
	parent?: string
	depotName?: string
	options?: string
	paths?: string[]
	ignored?: string[]
}

type RobomergeBranchOptions = {
	//////////////
	// BranchBase
	rootPath: string
	isDefaultBot: boolean
	emailOnBlockage: boolean // if present, completely overrides BotConfig

	flowsTo: string[]
	forceFlowTo: string[]
	defaultFlow: string[]
	resolver: string | null
	aliases: string[]
	badgeProject: string | null

	////////////////////
	// NodeOptionFields
	disabled: boolean
	forceAll: boolean
	blockAssetFlow: string[]
	blockAssetReconsider: string[]
	disallowDeadend: boolean

	streamServer: string
	streamDepot: string
	streamName: string
	streamSubpath: string
	workspace: (string | null)

	additionalSlackChannelForBlockages: string
	postMessagesToAdditionalChannelOnly: boolean
	ignoreBranchspecs: boolean
	enableBackout: boolean
	ignoreUnknownTargets: boolean
	branchNamesToIgnore: string[]
	lastGoodCLPath: string

	initialCL: number
	forcePause: boolean

	disallowSkip: boolean
	disallowShelfSubmit: boolean
	incognitoMode: boolean

	excludeAuthors: string[] // if present, completely overrides BotConfig
	excludeDescriptions: string[] // if present, completely overrides BotConfig

	slowMergeNoRetrySeconds: number
}

export type RobomergeBranchSpec = Partial<RobomergeBranchOptions> & {
	name: string
}

// copied from branchdefs.ts
type IntegrationWindowPane = {
	// if day not specified, daily
	dayOfTheWeek?: 'sun' | 'mon' | 'tue' | 'wed' | 'thu' | 'fri' | 'sat'
	startHourUTC: number
	durationHours: number
}

type EdgeOptionFields = {
	lastGoodCLPath: string
	additionalSlackChannel: string
	postOnlyToAdditionalChannel: boolean
	initialCL: number
	p4MaxRowsOverride: number // use with care and check with p4 admins
	integrationMethod: string

	disallowSkip: boolean
	incognitoMode: boolean
	terminal: boolean // changes go along terminal edges but no further
	forcePause: boolean

	slowMergeNoRetrySeconds: number

	excludeAuthors: string[]
	excludeDescriptions: string[]

	// by default, specify when gate catch ups are allowed; can be inverted to disallow
	integrationWindow: IntegrationWindowPane[]
	invertIntegrationWindow: boolean

	implicitCommands: string[]

	ignoreInCycleDetection: boolean

	// if set, still generate workspace but use this name
	workspaceNameOverride: string

	branchspec: string

	approval: {
		description: string
		channelId: string
		block: boolean
		approverFilter?: { name: string, parameters: string[] }
	}

	changelistFilter: {
		name: string
		mode: string
		parameters: string[]
	}

	disallowShelfSubmit: boolean
}

export type EdgeProperties = Partial<EdgeOptionFields> & {
	from: string
	to: string
}

export type BranchSpecDefinition = {
	name: string
	from: string
	to: string
}

const NUM_WAIT_INTERVALS = 30
export async function retryWithBackoff<T extends {}>(desc: string, f: (last: boolean) => Promise<T | null>): Promise<T> {
	let sleepTime = .5
	for (let safety = 0; safety < NUM_WAIT_INTERVALS; ++safety) {
		const result = await f(safety === NUM_WAIT_INTERVALS - 1)
		if (result) {
			return result
		}

		await System.sleep(sleepTime)
		sleepTime *= 1.2 // roughly 3 second interval after 10 tries, 20s after 20
	}
	throw new Error(desc + ' timed out')
}

export abstract class FunctionalTest {
	// Edge server federated to the commit (p4docker). Set once in tests.ts after
	// p4edge.init(); accessed by p4Client() when a workspace is pinned to the edge.
	static p4edge?: Perforce
	static readonly EDGE_SERVER_ID = 'FunctionalTestServer_Edge1'

	readonly testName: string
	botName!: string

	constructor(protected p4: Perforce, overrideTestName?: string) {
		this.testName = overrideTestName || this.constructor.name
	}

	// Override in tests that want specific streams' user workspaces created on the
	// edge instead of the commit. Used by createStreamsAndWorkspaces.
	getEdgePinnedStreams(): string[] { return [] }

	static readonly dfltStreamOpts = {
		owner: 'root',
		parent: 'none',
		options: 'allsubmit unlocked notoparent nofromparent mergedown',
		paths: ['\n\tshare ...']
	}

	abstract setup(): Promise<void>;

	abstract run(): Promise<any>;
	abstract getBranches(): RobomergeBranchSpec[];
	getEdges(): EdgeProperties[] { return [] }
	getBranchspecs(): BranchSpecDefinition[] { return [] }
	getMacros(): {[name:string]: string[]} { return {} }
	// Bot-level branchmap keys merged into this test's bot config (e.g. jiraOnSkip + jira). None by default.
	getBotSettings(): {[key: string]: any} { return {} }
	abstract verify(): Promise<any>;

	allowSyntaxErrors() { return false }

	workspaceName(user: string, name: string) {
		return [user, this.testName, name].join('_')
	}

	getStreamPath(stream: Stream): string;
	getStreamPath(name: string, depotName?: string): string;
	getStreamPath(arg0: Stream | string, depotName?: string): string {
		let name: string = typeof(arg0) === 'object' ? arg0.name : arg0
		let depot: string = (typeof(arg0) === 'object' ? arg0.depotName : depotName) || this.testName
		return `//${depot}/${name}`
	}

	fullBranchName(branch: string) {
		return this.testName + P4Util.escapeBranchName(branch)
	}

	streamSpec(stream: Stream): string;
	streamSpec(namearg: string, streamType: StreamType, parent?: string, depotName?: string): string;
	streamSpec(arg0: Stream | string, streamType?: StreamType, parent?: string, depotName?: string) {
		const stream: Stream = 
			(typeof(arg0) === 'object') ? arg0 : 
			{
				name: arg0,
				streamType: streamType!,
				parent,
				depotName,
			}
		
		const spec = P4Util.specFormat(
			['Stream', this.getStreamPath(stream.name, stream.depotName)],
			['Owner', stream.owner || FunctionalTest.dfltStreamOpts.owner],
			['Name', stream.name],
			['Parent', stream.parent ? this.getStreamPath(stream.parent, stream.depotName) : FunctionalTest.dfltStreamOpts.parent],
			['ParentView', 'inherit'], // required by p4 2021.1
			['Type', stream.streamType],
			['Description', '\n\tCreated by root.'],
			// development streams given fromparent - let's see if it matters
			['Options', stream.options || FunctionalTest.dfltStreamOpts.options],
			['Paths', [...FunctionalTest.dfltStreamOpts.paths, ...stream.paths || []].join('\n\t')],
			['Ignored', [...stream.ignored || [""]].join('\n\t')]
		)
		if (VERBOSE) console.log(spec)
		return spec
	}

	depotSpec(name?: string) {
		name = name || this.testName
		return P4Util.specFormat(
			["Depot", name],
			["Owner", "root"],
			["Description", "\n\tCreated by root."],
			["Type", "stream"],
			["StreamDepth", `//${name}/1`],
			["Map", name + '/...']
		)
	}

	branchSpec(name: string, view:string) {
		return P4Util.specFormat(
			["Branch", name],
			["Owner", "root"],
			["Description", "\n\tCreated by root."],
			["Options", "unlocked"],
			["View", view]
		)
	}

	protected makeBranchDef(stream: string, to: string[], forceAll?: boolean): RobomergeBranchSpec {
		const name = this.fullBranchName(stream)
		return {
			streamDepot: this.testName,
			name, aliases: [name + '_alias'],
			streamName: stream,
			flowsTo: to.map(str => this.fullBranchName(str)),
			forceFlowTo: [],
			forceAll: !!forceAll
		}
	}

	protected makeEdgeProperties(from: string, to: string, props: Partial<EdgeProperties>): EdgeProperties {
		return {from: this.fullBranchName(from), to: this.fullBranchName(to), ...props}
	}


	protected makeForceAllBranchDef(stream: string, to: string[]): RobomergeBranchSpec {
		return this.makeBranchDef(stream, to, true)
	}

	p4Client(user: string, stream: string, depotName?: string, serverId?: string) {
		const ws = [user, this.testName, ...(depotName ? [depotName] : []), stream].join('_')
		// Edge-pinned clients must be created against the edge p4d (commit will
		// reject ServerID-tagged client specs that don't match its own serverID).
		const p4 = serverId === FunctionalTest.EDGE_SERVER_ID && FunctionalTest.p4edge
			? FunctionalTest.p4edge
			: this.p4
		return this.addClient(new P4Client(p4, user, ws, WORKSPACES_ROOT + ws, this.getStreamPath(stream, depotName), stream, serverId))
	}

	error(...err: string[]) {
		this.log(err, 'error')
	}

	warn(...warn: string[]) {
		this.log(warn, 'warn')
	}

	info(...info: string[]) {
		this.log(info, 'info')
	}

	debug(...debug: string[]) {
		this.log(debug, 'debug')
	}

	verbose(...verbose: string[]) {
		this.log(verbose, 'verbose')
	}

	private log(msg: string[], level: string) {
		console.log((this.testName + ':').padEnd(32) + `${colors[level](msg.join('\n'))}`)
	}

	async getBranchState(stream: string) {
		return new BranchState(await FunctionalTest.getBranchState(this.botName, this.fullBranchName(stream)))
	}

	async getEdgeState(sourceStream: string, targetStream: string) {
		return (await this.getBranchState(sourceStream)).getEdgeState(this.fullBranchName(targetStream))
	}

	static async getBranchState(botName: string, nodeName: string): Promise<any> {

		nodeName = nodeName.toUpperCase()
		const url = BRANCH_INFO_URL_TEMPLATE
			.replace('<bot>', botName)
			.replace('<branch>', nodeName.toUpperCase())

		const errorPrefix = "couldn't query branch info: "

		let json: { [key: string]: any }

		try {
			json = await getJson(url)
		}
		catch (err: any) {
			throw new Error(err.toString() + ': ' + (await err.responseBody))
		}

		if (!json.branch) {
			throw new Error(errorPrefix + `no branch found for ${botName}:${nodeName}`)
		}

		if (!json.branch.edges) {
			throw new Error(errorPrefix + `no edges found for ${botName}:${nodeName}`)
		}

		return json.branch
	}

	async ensureDeferred(sourceStream: string) {
		this.info(`Ensuring ${sourceStream} is deferred`)
		const branchState = await this.getBranchState(sourceStream)
		if (!branchState.isDeferred()) {
			throw new Error(`${sourceStream} is not deferred (blockage.type !== 'deferred')!`)
		}
	}

	async ensureBlocked(sourceStream: string, targetStream?: string) {
		if (targetStream) {
			const edgeDisplayName = `${sourceStream} -> ${targetStream}`
			this.info(`Ensuring ${edgeDisplayName} is blocked`)
			const edgeState = await this.getEdgeState(sourceStream, targetStream)
			if (!edgeState.isBlocked()) {
				throw new Error(`${edgeDisplayName} isn't blocked!`)
			}
		}
		else {
			this.info(`Ensuring ${sourceStream} is blocked`)
			const branchState = await this.getBranchState(sourceStream)
			if (!branchState.isBlocked()) {
				throw new Error(`${sourceStream} isn't blocked!`)
			}
		}
	}

	async ensureNotBlocked(sourceStream: string, targetStream?: string) {
			const branchState = await this.getBranchState(sourceStream)
			if (targetStream) {
				const edgeDisplayName = `${sourceStream} -> ${targetStream}`
				this.info(`Ensuring ${edgeDisplayName} is not blocked`)
				if (branchState.isBlocked()) {
					throw new Error(`${sourceStream} (node) is blocked!`)
				}

				const edgeState = branchState.getEdgeState(this.fullBranchName(targetStream))
				if (edgeState.isBlocked()) {
					throw new Error(`${edgeDisplayName} is blocked!`)
				}
			}
			else {
				this.info(`Ensuring ${sourceStream} isn't blocked`)
				if (branchState.isBlocked()) {
					throw new Error(`${sourceStream} (node) is blocked!`)
				}
			}
	}

	/**
	 * Map of users (testuser1, testuser2, etc.) and their maps <stream: P4Client>
	 */
	private clients = new Map<string, Map<string, P4Client>>()
	nodes: string[] = []
	private edges: [string, string][] = []

	getClient(stream: string, username = 'testuser1', depotName?: string) {
		if (this.clients.size === 0) {
			throw new Error(`No clients set up for ${this.testName}`)
		}
		const allUserClients = this.clients.get(username)
		if (!allUserClients) {
			throw new Error(`${username} has no clients set up in client mappings`)
		}
		const key = this.getStreamPath(stream, depotName)
		const client = allUserClients.get(key)

		if (!client) {
			throw new Error(`${username} has no client for stream ${key}`)
		}
		return client
	}

	private addClient(client: P4Client): P4Client {
		let clientMap = this.clients.get(client.user)
		if (!clientMap) {
			clientMap = new Map<string, P4Client>();
		}
		//const key = this.getStreamPath(client.stream)
		const key = client.stream
		if (clientMap.has(key)) {
			throw new Error(`Client list for ${client.user} already contains entry for stream ${key}`)
		}
		clientMap.set(key, client)
		this.clients.set(client.user, clientMap)
		return client
	}

	async createStreamsAndWorkspaces(streams: Stream[], depotName?: string, users = ['testuser1']) {
		for (const stream of streams) {
			await this.p4.stream(this.streamSpec(stream))
		}

		const edgeStreams = new Set(this.getEdgePinnedStreams())

		// Edge-pinned clients must reference streams that have already replicated to the edge.
		// The edge runs `pull -i 1` so it lands quickly, but tests move faster - wait explicitly.
		if (edgeStreams.size > 0 && FunctionalTest.p4edge) {
			await Promise.all(streams
				.filter(s => edgeStreams.has(s.name))
				.map(s => FunctionalTest.p4edge!.waitForStream(this.getStreamPath(s.name, depotName))))
		}

		const workspaceCreationPromises: Promise<void>[] = []
		users.forEach((username) => {
			for (const stream of streams) {
				const serverId = edgeStreams.has(stream.name) ? FunctionalTest.EDGE_SERVER_ID : undefined
				const client = this.p4Client(username, stream.name, depotName, serverId)
				workspaceCreationPromises.push(client.create(P4Util.specForClient(client)))
			}
		})

		await Promise.all(workspaceCreationPromises)
	}

	populateStreams(streams: Stream[]) {
		return Promise.all(
			streams
				.filter(s => s.streamType !== 'mainline')
				.map(s => this.p4.populate(
					this.getStreamPath(s.name),
					`Initial branch of files from ${s.parent}`
				))
		)
	}

	// for now, all added branches assumed to come from same source branch
	async addTargetBranches(branches: RobomergeBranchSpec[], from: string, edgeProps?: EdgeProperties[]) {
		const rootClient = await getRootDataClient(this.p4, 'RoboMergeData_BranchMaps')

		const branchSpecFilename = this.botName.toLowerCase() + '.branchmap.json'

		// note only one test can safely use this unless we add some kind of change queue
		const botFileContentJson = await P4Util.readFile(rootClient, branchSpecFilename)
		const botFileContent = JSON.parse(botFileContentJson)
		const fromFullName = this.fullBranchName(from)
		for (const branchInBot of botFileContent.branches) {
			if (branchInBot.name === fromFullName) {
				branchInBot.flowsTo = [
					...(branchInBot.flowsTo || []),
					...branches.map(b => b.name)
				]
			}
		}

		botFileContent.branches = [...botFileContent.branches, ...branches]

		if (edgeProps) {
			botFileContent.edges = [...(botFileContent.edges || []), ...edgeProps]
		}
		P4Util.editFileAndSubmit(rootClient, branchSpecFilename, JSON.stringify(botFileContent), 'added branch')
	}

	async checkHeadRevision(stream: string, filename: string, expectedRev: number, depotName?: string) {
		const depotFileStr = `${this.getStreamPath(stream, depotName)}/${filename}`
		this.info(`Ensuring ${depotFileStr} has exactly ${expectedRev} revisions`)

		// Check for non-existant file request -- requires different use of p4.fstat
		let statResult: string
		if (expectedRev <= 0) {
			try {
				statResult = await this.p4.fstat(depotFileStr)
			}
			catch (e: any) {
				const [err] = e as [Error, string]
				statResult = err.toString()
			}

			if (statResult.indexOf('no such file(s).') < 0) {
				throw new Error(`Expected no revision of ${depotFileStr}. Perforce returned:\n${statResult}`)
			}
		}
		else {
			statResult = await this.p4.fstat(depotFileStr)
			let headRev = parseInt(statResult.split(' ')[2])
			if (headRev !== expectedRev) {
				throw new Error(`Unexpected head revision of ${depotFileStr}. (Expected: ${expectedRev}, actual: ${headRev})`)
			}
		}
	}

	async checkDescriptionContainsEdit(stream: string, requiredList?: string[], unexpectedTerms?: string[], depotName?: string) {
		this.info('Checking description of last commit to ' + stream)
		this.getClient(stream, undefined, depotName).changes(1)
			.then((changes: Change[]) => {
				const description = changes[0]!.description.toLowerCase()
				for (const required of (requiredList || ['edited file'])) { // default to look for description in editFileAndSubmit
					if (description.indexOf(required.toLowerCase()) < 0) {
						this.error(description)
						throw new Error(`Expected '${required}' to appear in description`)
					}
				}
				if (unexpectedTerms) {
					for (const bawal of unexpectedTerms) {
						if (description.indexOf(bawal.toLowerCase()) >= 0) {
							this.error(description)
							throw new Error(`Unexpected '${bawal}' in description`)
						}
					}
				}
			})
	}


	async verifyStompRequest(source: string, target: string, edgeState: EdgeState) {
		if (!edgeState.isBlocked()) {
			throw new Error('edge must be blocked to stomp!')
		}

		const conflictCl = edgeState.conflict && edgeState.conflict.change
		const sourceBranchName = this.fullBranchName(source)
		const targetBranchName = this.fullBranchName(target)

		// verify stomp
		const endpoint = OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', sourceBranchName)
			.replace('<op>', 'verifystomp')
		const url = `${endpoint}?cl=${conflictCl}&target=${targetBranchName}`
		let verifyResult: any

		try {
			const post = bent('POST', 'json', 200, 400, 500)
			verifyResult = await post(url)

			if (verifyResult.statusCode == 500) {
				console.log(verifyResult)
				throw new Error(`Verify returned 500 (${verifyResult})`)
			}
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Verifying Stomp with Url "${url}" returned an error.`)
		}

		return verifyResult
	}

	async performStompRequest(source: string, target: string, edgeState: EdgeState) {
		const conflictCl = edgeState.conflict && edgeState.conflict.change
		const sourceBranchName = this.fullBranchName(source)
		const targetBranchName = this.fullBranchName(target)

		const stompEndpoint = OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', sourceBranchName)
			.replace('<op>', 'stompchanges')
		const url = `${stompEndpoint}?cl=${conflictCl}&target=${targetBranchName}`

		// note tests are currently calling performStomp even if verifyRequest fails
		const post = bent('POST', 200, 400, 500)
		let response: bent.BentResponse
		try {
			response = await post(url) as bent.BentResponse
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Performing Stomp with Url "${url}" returned an error.`)
		}
		return {
			statusCode: response.statusCode,
			body: response
		}
	}

	// Approve & Submit: resolve a blocking-approval conflict by committing the change.
	async performApproveRequest(source: string, target: string, conflictCl: number) {
		const approveEndpoint = OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', this.fullBranchName(source))
			.replace('<op>', 'approve')
		const url = `${approveEndpoint}?cl=${conflictCl}&target=${this.fullBranchName(target)}`

		const post = bent('POST', 200, 400, 403, 500)
		let response: bent.BentResponse
		try {
			response = await post(url) as bent.BentResponse
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Performing Approve with Url "${url}" returned an error.`)
		}
		return {
			statusCode: response.statusCode,
			body: response
		}
	}

	async verifyAndPerformApprove(source: string, target: string) {
		const edgeState = await this.getEdgeState(source, target)
		if (!edgeState.isBlocked()) {
			throw new Error('edge must be blocked to approve!')
		}
		const conflictCl = edgeState.conflict && edgeState.conflict.change
		if (!conflictCl) {
			throw new Error('no conflict cl in edge state')
		}

		this.info(`Approve ${source} -> ${target} @ CL#${conflictCl}`)
		const result = await this.performApproveRequest(source, target, conflictCl)
		if (result.statusCode !== 200) {
			throw new Error(`Approve of CL ${conflictCl} to ${target} returned ${result.statusCode}, expected 200`)
		}
		this.verbose('Waiting for RoboMerge to process Approve')
		await this.waitForRobomergeIdle()
		return result
	}

	// submit_shelf through the web op route, as an automated resolver would. Answers once the
	// shelf is submitted or refused; body is the parsed JSON on success, the message otherwise.
	async performSubmitShelfRequest(source: string, target: string, cl: number, shelfCl: number, resolvedBy?: string) {
		const endpoint = OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', this.fullBranchName(source))
			.replace('<op>', 'submit_shelf')
		let url = `${endpoint}?cl=${cl}&target=${this.fullBranchName(target)}&shelfCl=${shelfCl}`
		if (resolvedBy) {
			url += `&resolvedBy=${encodeURIComponent(resolvedBy)}`
		}

		const post = bent('POST', 200, 400, 403, 500)
		let statusCode: number
		let text: string
		try {
			const response = await post(url) as bent.BentResponse
			statusCode = response.statusCode
			text = await response.text()
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Performing submit_shelf with Url "${url}" returned an error.`)
		}
		let body: any = text
		try {
			body = JSON.parse(text)
		}
		catch { /* a refusal is a plain message */ }
		return { statusCode, body, message: typeof body === 'string' ? body : body.message as string }
	}

	// submit_shelf_as through the web route: answers once the shelf is submitted or refused
	async performSubmitShelfAsRequest(shelfCl: number, user: string) {
		const url = `${ROBOMERGE_DOMAIN}/api/shelf/submit_as?shelfCl=${shelfCl}&user=${encodeURIComponent(user)}`

		const post = bent('POST', 200, 400, 403, 500)
		let statusCode: number
		let text: string
		try {
			const response = await post(url) as bent.BentResponse
			statusCode = response.statusCode
			text = await response.text()
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Performing submit_shelf_as with Url "${url}" returned an error.`)
		}
		let body: any = text
		try {
			body = JSON.parse(text)
		}
		catch { /* a refusal is a plain message */ }
		return { statusCode, message: typeof body === 'string' ? body : body.message as string,
			submittedCl: typeof body === 'string' ? undefined : body.data && body.data.submittedCl as number | undefined }
	}

	// CLs the track-changes page finds by walking forward from `cl`, as strings
	async trackChangeCLs(cl: number): Promise<string[]> {
		const get = bent('GET', 'json', 200, 400, 500, 503)
		const result = await get(`${ROBOMERGE_DOMAIN}/trackchange?cl=${cl}`) as any
		if (!result?.data?.changes) {
			throw new Error(`trackchange for CL ${cl} returned no changes: ${JSON.stringify(result)}`)
		}
		return Object.keys(result.data.changes)
	}

	async verifyBackoutRequest(cl: number, serverId?: string) {
		let url = `${ROBOMERGE_DOMAIN}/api/backout/verify?cl=${cl}`
		if (serverId) {
			url += `&serverId=${encodeURIComponent(serverId)}`
		}
		const get = bent('GET', 'json', 200, 400, 500)
		return await get(url) as any
	}

	// acknowledge: comma-separated non-blocking warning kinds, as a non-interactive caller
	// must send (the confirmation page sends what it displayed).
	async performBackoutRequest(cl: number, serverId?: string, acknowledge?: string) {
		let url = `${ROBOMERGE_DOMAIN}/api/backout/execute?cl=${cl}`
		if (serverId) {
			url += `&serverId=${encodeURIComponent(serverId)}`
		}
		if (acknowledge) {
			url += `&acknowledge=${encodeURIComponent(acknowledge)}`
		}
		const post = bent('POST', 200, 400, 500)
		try {
			const response = await post(url) as bent.BentResponse
			return { statusCode: response.statusCode, body: response }
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Performing Backout with Url "${url}" returned an error.`)
		}
	}

	async verifyUnlockRequest(source: string, target: string, edgeState: EdgeState) {
		if (!edgeState.isBlocked()) {
			throw new Error('edge must be blocked to unlock!')
		}

		const conflictCl = edgeState.conflict && edgeState.conflict.change
		const sourceBranchName = this.fullBranchName(source)
		const targetBranchName = this.fullBranchName(target)

		// verify unlock
		const endpoint = OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', sourceBranchName)
			.replace('<op>', 'verifyunlock')
		const url = `${endpoint}?cl=${conflictCl}&target=${targetBranchName}`
		let verifyResult: any

		try {
			const post = bent('POST', 'json', 200, 400)
			verifyResult = await post(url)
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Verifying Unlock with Url "${url}" returned an error.`)
		}

		return verifyResult
	}

	async performUnlockRequest(source: string, target: string, edgeState: EdgeState) {
		const conflictCl = edgeState.conflict && edgeState.conflict.change
		const sourceBranchName = this.fullBranchName(source)
		const targetBranchName = this.fullBranchName(target)

		const unlockEndpoint = OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', sourceBranchName)
			.replace('<op>', 'unlockchanges')
		const url = `${unlockEndpoint}?cl=${conflictCl}&target=${targetBranchName}`

		const post = bent('POST', 200, 400, 500)
		let response: bent.BentResponse
		try {
			response = await post(url) as bent.BentResponse
		}
		catch (err: any) {
			this.error(err)
			throw new Error(`Performing Unlock with Url "${url}" returned an error.`)
		}
		return {
			statusCode: response.statusCode,
			body: response
		}
	}

	async reconsider(source: string, cl: number, target?: string, commandOverride?: string) {
		const sourceBranchName = this.fullBranchName(source)

		let reconsiderEndpoint
		if (target) {
			reconsiderEndpoint = EDGE_OPERATION_URL_TEMPLATE.replace('<edge>', this.fullBranchName(target))
		}
		else {
			reconsiderEndpoint = OPERATION_URL_TEMPLATE	
		}

		const url = (reconsiderEndpoint
			.replace('<bot>', this.botName)
			.replace('<node>', sourceBranchName)
			.replace('<op>', 'reconsider')) + `?cl=${commandOverride ? encodeURIComponent(cl + ' ' + commandOverride) : cl}`;

		try {
			await bent('POST', 'string', 200)(url)
		}
		catch (err: any) {
			throw 'Reconsider error: ' + (await err.responseBody)
		}
	}

	async pauseEdge(source: string, target: string, message: string) {
		await this.edgeOp(source, target, 'pause', `?msg=${encodeURIComponent(message)}`)
	}

	async unpauseEdge(source: string, target: string) {
		await this.edgeOp(source, target, 'unpause')
	}

	protected async edgeOp(source: string, target: string, op: string, query: string = '') {
		const url = EDGE_OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', this.fullBranchName(source))
			.replace('<edge>', this.fullBranchName(target))
			.replace('<op>', op) + query

		try {
			await bent('POST', 'string', 200)(url)
		}
		catch (err: any) {
			throw new Error(`${op} error: ` + (await err.responseBody))
		}
	}

	// Everything in a conflict's Slack thread: first the original post, then the replies
	async getSlackThreadMessages(cl: number, target: string, optChannel?: string): Promise<string[]> {
		const targetName = this.fullBranchName(target).toUpperCase()
		const json = await getJson(DUMMY_SLACK_DOMAIN + '/posted/' + (optChannel || this.botName.toLowerCase()))
		const perTargetThreads = json as unknown as [string, DummyThread[]][]
		for (const [threadTarget, dummyThreads] of perTargetThreads) {
			if (threadTarget === targetName) {
				const thread = dummyThreads.find(dt => dt.CL == cl)
				if (thread) {
					return thread.messages
				}
			}
		}
		return []
	}

	wasMessagePostedToSlack(channel: string, cl: number, target: string) {
		const targetName = this.fullBranchName(target).toUpperCase()
		return getJson(DUMMY_SLACK_DOMAIN + '/posted/' + channel)
			.then(json => {
				const perTargetThreads = json as unknown as [string, DummyThread[]][]
				for (const [target, dummyThreads] of perTargetThreads) {
					if (target === targetName) {
						return dummyThreads.filter(dt => dt.CL == cl).length == 1
					}
				}
				return false
			})
	}

	async wasConflictMessagePostedToSlack(sourceStream: string, targetStream: string, optChannel?: string)
		: Promise<[boolean, number]>
	{
		const edgeState = await this.getEdgeState(sourceStream, targetStream)

		const conflictCl = edgeState.conflict && edgeState.conflict.change
		if (!conflictCl) {
			throw new Error('no conflict cl in edge state')
		}

		return [await this.wasMessagePostedToSlack(optChannel || this.botName.toLowerCase(), conflictCl, targetStream), conflictCl]
	}

	async ensureConflictMessagePostedToSlack(sourceStream: string, targetStream: string, optChannel?: string) {
		const edgeDisplayName = `${sourceStream} -> ${targetStream}`
		const channelMessage = optChannel ? `to '${optChannel}' ` : ''
		this.info(`Ensuring conflict message sent ${channelMessage}for ${edgeDisplayName}`)

		// The conflict lands in edge state before RoboMerge finishes posting the
		// Slack notification, so poll for the message instead of checking once.
		await retryWithBackoff(`no message sent ${channelMessage}for ${edgeDisplayName}`, async () => {
			const [messageSent] = await this.wasConflictMessagePostedToSlack(sourceStream, targetStream, optChannel)
			return messageSent || null
		})
	}

	async ensureNoConflictMessagePostedToSlack(sourceStream: string, targetStream: string, optChannel?: string) {
		const edgeDisplayName = `${sourceStream} -> ${targetStream}`
		const channelMessage = optChannel ? `to '${optChannel}' ` : ''
		this.info(`Ensuring no conflict message sent ${channelMessage}for ${edgeDisplayName}`)

		const [messageSent, conflictCl] = await this.wasConflictMessagePostedToSlack(sourceStream, targetStream, optChannel)
		if (messageSent) {
			throw new Error(`unexpected message sent ${channelMessage}for CL#${conflictCl} (${edgeDisplayName})`)
		}
	}

	async verifyAndPerformStomp(source: string, target: string, additionalSlackChannel?: string) {
		const edgeState: EdgeState = await this.getEdgeState(source, target)

		const conflictCl: number | undefined = edgeState.conflict && edgeState.conflict.change
		if (!conflictCl) {
			throw new Error('no conflict cl in edge state')
		}

		const checkSlack = async () => {
			const slackChannel = this.botName.toLowerCase()
			const channelsStr = slackChannel + (additionalSlackChannel ? ' and ' + additionalSlackChannel : '')

			this.info(`Ensuring Slack message sent to ${channelsStr} for CL#${conflictCl}`)

			const channels = [slackChannel]
			if (additionalSlackChannel) {
				channels.push(additionalSlackChannel)
			}

			await Promise.all(channels.map(channel =>
				this.ensureConflictMessagePostedToSlack(source, target, channel)))
		}

		this.info(`Stomp ${source} -> ${target} @ CL#${conflictCl}`)
		const [verifyResult] = await Promise.all([
			this.verifyStompRequest(source, target, edgeState),
			checkSlack()
		])

		if (verifyResult.requestResult !== 'Valid')
		{
			this.warn(verifyResult.message)
			throw new Error('Stomp verify returned unexpected values')
		}

		// attempt stomp
		const stompResult = await this.performStompRequest(source, target, edgeState)
		this.verbose('Waiting for RoboMerge to process Stomp')
		await this.waitForRobomergeIdle()

		return { verify: verifyResult, stomp: stompResult }
	}

	async verifyAndPerformUnlock(source: string, target: string, additionalSlackChannel?: string) {
		const edgeState: EdgeState = await this.getEdgeState(source, target)

		const conflictCl: number | undefined = edgeState.conflict && edgeState.conflict.change
		if (!conflictCl) {
			throw new Error('no conflict cl in edge state')
		}

		const checkSlack = async () => {
			const slackChannel = this.botName.toLowerCase()
			const channelsStr = slackChannel + (additionalSlackChannel ? ' and ' + additionalSlackChannel : '')

			this.info(`Ensuring Slack message sent to ${channelsStr} for CL#${conflictCl}`)

			const channels = [slackChannel]
			if (additionalSlackChannel) {
				channels.push(additionalSlackChannel)
			}

			await Promise.all(channels.map(channel =>
				this.ensureConflictMessagePostedToSlack(source, target, channel)))
		}

		this.info(`Unlock ${source} -> ${target} @ CL#${conflictCl}`)
		const [verifyResult] = await Promise.all([
			this.verifyUnlockRequest(source, target, edgeState),
			checkSlack()
		])

		if (!verifyResult.validRequest)
		{
			this.warn(verifyResult.message)
			throw new Error('Unlock verify returned unexpected values')
		}

		// attempt stomp
		const stompResult = await this.performUnlockRequest(source, target, edgeState)
		this.verbose('Waiting for RoboMerge to process Unlock')
		await this.waitForRobomergeIdle()

		return { verify: verifyResult, stomp: stompResult }
	}

	async createShelf(source: string, target: string, skipAfterShelf?: boolean) {
		const edgeState = await this.getEdgeState(source, target)
		if (!edgeState.isBlocked()) {
			this.error('Failed to create shelf')
			throw new Error('edge must be blocked to create shelf!')
		}

		const conflictCl = edgeState.conflict && edgeState.conflict.change

		this.info(`Create shelf for ${source} -> ${target} @${conflictCl}`)

		const sourceBranchName = this.fullBranchName(source)
		const targetBranchName = this.fullBranchName(target)
		const targetClient = this.getClient(target)

		const endpoint = OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', sourceBranchName)
			.replace('<op>', 'create_shelf')
		const skipParam = skipAfterShelf ? '&skipAfterShelf=true' : ''
		const response = await bent('POST', 'string')
			(`${endpoint}?cl=${conflictCl}&target=${targetBranchName}&workspace=${targetClient.workspace}${skipParam}`)

		if (response !== 'ok') {
			throw new Error('unexpected response from create_shelf: ' + response)
		}

		// wait for RoboMerge to process
		await this.waitForRobomergeIdle()

		const changes = await targetClient.changes(1, true)
		if (changes.length === 0) {
			this.error('Failed to create shelf for ' + target)
			throw new Error('Failed to create shelf!')
		}
		return changes[0].change
	}

	// Skip the current blockage on source -> target via the set_last_cl edge op, exactly as
	// the skip web UI does. reasonCode drives Jira-on-skip status ('willredo' leaves the ticket
	// open, 'notrelevant' -> Won't Fix). Returns the skipped (conflict) CL for matching the Jira.
	async skip(source: string, target: string, reasonCode: 'willredo' | 'notrelevant'): Promise<number> {
		const edgeState = await this.getEdgeState(source, target)
		if (!edgeState.isBlocked()) {
			throw new Error('edge must be blocked to skip!')
		}
		const conflictCl = edgeState.conflict && edgeState.conflict.change
		if (!conflictCl) {
			throw new Error('no conflict cl in edge state')
		}

		const reasonText = reasonCode === 'notrelevant'
			? 'Work is not relevant to other branches'
			: 'User will redo work in the merge target'

		this.info(`Skip ${source} -> ${target} @${conflictCl} (${reasonCode})`)

		const endpoint = EDGE_OPERATION_URL_TEMPLATE
			.replace('<bot>', this.botName)
			.replace('<node>', this.fullBranchName(source))
			.replace('<edge>', this.fullBranchName(target))
			.replace('<op>', 'set_last_cl')
		const query = `?cl=${conflictCl}&reason=${encodeURIComponent(reasonText)}` +
			`&skipReasonCode=${reasonCode}&isSkip=true&unblock=true`

		await bent('POST', 'string', 200)(endpoint + query)
		await this.waitForRobomergeIdle()
		return conflictCl
	}

	storeNodesAndEdges() {
		const disabledBranches = new Set<string>()
		for (const spec of this.getBranches()) {
			if (spec.disabled) {
				disabledBranches.add(spec.name)
			}
		}
		for (const spec of this.getBranches()) {
			if (spec.disabled) continue
			this.nodes.push(spec.name)
			if (spec.flowsTo) {
				for (const target of spec.flowsTo) {
					if (disabledBranches.has(target)) continue
					this.edges.push([spec.name, target])
				}
			}
		}
	}

	async isRobomergeIdle(dump?: boolean): Promise<Map<string, number> | boolean | null>{

		const latestP4CLs = new Map<string, Promise<number>>()
		const clientByNode = new Map<string, P4Client>()
		for (const client of this.clients.get('testuser1')!.values()) {
			const node = this.fullBranchName(client.name)
			clientByNode.set(node, client)
			latestP4CLs.set(node, client.changes(1).then(changes => {
				if (!changes[0]) {
					throw new Error('No changes! ' + client.stream)
				}
				return changes[0].change
			}))
		}

		const unblockedBranchStates = new Map<string, BranchState>()
		const branchStateErrors: string[] = []
		await Promise.all(this.nodes.map(async (node) => {
			let json
			try {
				json = await FunctionalTest.getBranchState(this.botName, node)
			}
			catch (err: any) {
				branchStateErrors.push(err.toString())
				return
			}
			const state = new BranchState(json)
			if (!state.isBlocked() && !state.isDeferred()) {
				unblockedBranchStates.set(state.name, state)
			}
		}))

		if (branchStateErrors.length > 0) {
			if (branchStateErrors[0].indexOf('no edges found') >= 0) {
				// temp
				this.warn(branchStateErrors[0])
				return false
			}

			throw new Error('Branch state errors:\n' + branchStateErrors.join('\n'))
		}

		const filteredP4CLs = new Map<string, Promise<number>>()
		for (const [node, branchState] of unblockedBranchStates) {
			const rootPath = branchState.getRootPath()
			const client = clientByNode.get(node)
			if (rootPath && client && rootPath !== client.stream + '/...') {
				const pathStem = rootPath.endsWith('/...') ? rootPath.slice(0, -4) : rootPath
				filteredP4CLs.set(node, this.p4.changes(client.workspace, pathStem, 1).then(changes => {
					return changes[0] ? changes[0].change : 0
				}))
			}
		}

		for (const [node, bs] of unblockedBranchStates) {
			const branchState = await bs

			if (branchState.isPaused()) {
				continue
			}

			const status = branchState.getStatusMessage()
			if (status) {
				if (dump) {
					this.verbose(`${node} status: ${status} (active: ${branchState.isActive()} - ${branchState.getStatusMessage()})`)
				}
				return false
			}

			const p4CL = await (filteredP4CLs.get(node) ?? latestP4CLs.get(node)!)
			const rmCL = branchState.getLastCL()

			const queue = branchState.getQueue()
			if (queue.length > 0) {
				if (dump) {
					console.log(`${node} not idle: `, queue)
				}
				return false
			}

			if (rmCL < p4CL) {
				if (dump) {
					this.verbose(`RoboMerge is not idle: ${node} last CL ${rmCL} < ${p4CL}`)
				}
				return false
			}
		}

		for (const [source, target] of this.edges) {
			const branchState = unblockedBranchStates.get(source)
			if (!branchState) {
				continue
			}

			const edgeState = branchState.getEdgeState(target)
			if (!edgeState.isBlocked() && !edgeState.isPaused()) {
				const p4CL = await (filteredP4CLs.get(source) ?? latestP4CLs.get(source)!)
				const rmCL = edgeState.getLastCL()
				if (rmCL < p4CL) {
					const gateClosed = edgeState.getGateClosedMessage()
					if (gateClosed) {
						this.verbose(`${target} gate closed: '${gateClosed}'`)
					}
					else {
						if (dump) {
							let msg = `RoboMerge is not idle: ${source} -> ${target} last CL ${rmCL} < ${p4CL}`
							const gateCL = edgeState.getLastGoodCL()
							if (gateCL) {
								msg += ` (gate: ${gateCL})`
							}
							this.verbose(msg)
						}
						return false
					}
				}
			}
		}

		// when idle, produce a map of edge names to tick counts for edges neither blocked nor waiting for a gate
		const ticksToWaitFor = new Map<string, number>([...unblockedBranchStates]
			.filter(([_, node]) => !node.getEdges().every(e => e.getGateClosedMessage()))
			.map(([name, node]) => [name, node.getTickCount()]))

		return ticksToWaitFor.size > 0 ? ticksToWaitFor : true
	}

	waitForRobomergeIdle(dump = false) {
		let tickCountsOnFirstIdle: Map<string, number> | null = null
		return retryWithBackoff('Waiting for idle', async (last: boolean) => {
			const tickCounts = await this.isRobomergeIdle(dump || last)
			if (tickCounts === true) {
				return true
			}

			if (!tickCounts) {
				tickCountsOnFirstIdle = null
			}
			else if (!tickCountsOnFirstIdle) {
				tickCountsOnFirstIdle = tickCounts
			}
			else {
				return [...tickCounts].filter(([k, v]) => v <= (tickCountsOnFirstIdle!.get(k) || 0))
  					.length === 0
			}
			return false
		});
	}
}

/**************************
 * PERFORCE HELPER COMMANDS
 **************************/
export class P4Util {
	static clientDefaults(): [string, string][] {
		return [
			['Description', 'Unit test workspace.'],
			['Options', 'noallwrite noclobber nocompress unlocked nomodtime normdir'],
			['SubmitOptions', 'submitunchanged'],
			['LineEnd', 'local']
		]
	}

	static specFormat(...items: [string, string][]) {
		return items.map(([k, v]) => `${k}: ${v}\n`).join('\n')
	}

	static clientSpec(workspace: string, user: string, path: string, stream: string, serverId?: string) {
		const fields: [string, string][] = [
			...this.clientDefaults(),
			['Client', workspace],
			['Owner', user],
			['Root', path],
			['Stream', stream],
			['View', `\n\t${stream}/... //${workspace}/...`]
		]
		if (serverId) {
			fields.push(['ServerID', serverId])
		}
		return this.specFormat(...fields)
	}

	static specForClient(client: P4Client) {
		return this.clientSpec(client.workspace, client.user, client.root, client.stream, client.serverId)
	}

	static async submit(client: P4Client, description: string) {
		const submitResult = await client.submit(description)
		const match = submitResult.match(/Change (\d+) submitted./) ||
			submitResult.match(/Change \d+ renamed change (\d+) and submitted./)
		return parseInt(match![1])
	}
	
	// put file ops in a static class?
	static addFile(client: P4Client, name: string, content: string, binary?: boolean) {
		return System.writeFile(Path.join(client.root, name), content)
			.then(() => client.add(name, binary))
	}
	
	static readFile(client: P4Client, name: string) {
		return System.readFile(Path.join(client.root, name))
	}

	static editFile(client: P4Client, name: string, newContent: string) {
		return client.edit(name)
			.then(() => System.writeFile(Path.join(client.root, name), newContent))
	}

	static addFileAndSubmit(client: P4Client, name: string, content: string, binary?: boolean) {
		return this.addFile(client, name, content, binary)
			.then(() => this.submit(client, `Adding file ${name}`))
	}

	static editFileAndSubmit(client: P4Client, name: string, newContent: string, robomergeCommand?: string, submitMessage?: string) {
		let commitMessage = submitMessage || `Edited file '${name}'`
		if (robomergeCommand) {
			commitMessage += '\n#robomerge ' + robomergeCommand
		}
		return this.editFile(client, name, newContent)
			.then(() => this.submit(client, commitMessage!))
	}

	static deleteFileAndSubmit(client: P4Client, name: string, robomergeCommand?: string) {
		let commitMessage = `Delete file '${name}'`
		if (robomergeCommand) {
			commitMessage += '\n#robomerge ' + robomergeCommand
		}
		return client.delete(name)
			.then(() => this.submit(client, commitMessage))
	}

	// Open `oldName` for edit, then p4 move to `newName`, then submit. Produces a CL with
	// both move/delete and move/add records — needed to exercise transfer()'s move branch.
	static moveFileAndSubmit(client: P4Client, oldName: string, newName: string, submitMessage?: string) {
		const commitMessage = submitMessage || `Move '${oldName}' to '${newName}'`
		return client.edit(oldName)
			.then(() => client.move(oldName, newName))
			.then(() => this.submit(client, commitMessage))
	}
	
	static escapeBranchName(stream: string) {
		return stream.replace(/[^A-Za-z0-9]/g, '_')
	}
}
