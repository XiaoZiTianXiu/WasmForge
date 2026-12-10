// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import * as Sentry from '@sentry/node';
import { ChildProcess, fork, ForkOptions, spawn } from 'child_process';
import * as fs from 'fs';
import * as os from 'os';
import { Analytics } from '../common/analytics';
import { Arg, readProcessArgs } from '../common/args';
import { closeSentry } from '../common/helper';
import { ContextualLogger } from '../common/logger';
import { initializePerforce } from '../common/perforce';
import { VersionReader } from '../common/version';
import { configDirIsDepotPath } from './config-loader';
import { answerLogQueriesFrom } from './log-access';
import { branchesRequests, RoboServer } from './roboserver';
import { Session } from './session';
import { Vault } from './vault';

const tlsKeyFilename = 'rm-2022-05.key'

// Begin by intializing our logger and version reader
const watchdogStartupLogger = new ContextualLogger('Watchdog Startup')
VersionReader.init(watchdogStartupLogger)

const ENTRY_POINT = 'dist/robo/robo.js'
const RESPAWN_DELAY = 30
const AUTO_RESPAWN = false
const MEM_USAGE_INTERVAL_SECONDS = 5 * 60

const COMMAND_LINE_ARGS: {[param: string]: (Arg<any>)} = {
	hostInfo: {
		match: /^-hostInfo=(.+)$/,
		env: 'ROBO_HOST_INFO',
		dflt: os.hostname()
	},

	externalUrl: {
		match: /^-externalUrl=(.+)$/,
		env: 'ROBO_EXTERNAL_URL',
		dflt: 'https://127.0.0.1'
	},

	// Sentry environment designation -- use 'PROD' to enable Sentry bug tracking
	epicEnv: {
		match: /^(-epicEnv)$/,
		env: 'EPIC_ENV',
		parse: (str: string) => {
			return str.toLowerCase()
		},
		dflt: 'dev'
	},
	nodeEnv: {
		match: /^(-nodeEnv)$/,
		env: 'NODE_ENV',
		parse: (str: string) => {
			return str.toLowerCase()
		},
		dflt: 'development'
	},
	epicDeployment: {
		match: /^(-epicDeployment)$/,
		env: 'EPIC_DEPLOYMENT',
		parse: (str: string) => {
			return str.toLowerCase()
		},
		dflt: 'unknown'
	},
	noTLS: {
		match: /^(-noTLS)$/,
		parse: _str => true,
		env: 'ROBO_NO_TLS',
		dflt: false
	},
	watchdogPort: {
		match: /^-watchdogPort=(\d+)$/,
		env: 'ROBO_WATCHDOG_PORT',
		parse: (str: string) => {
			const val = parseInt(str)
			return isNaN(val) ? 4433 : val
		},
		dflt: 4433
	},
	sentryDsn: {
		match: /^-sentryDsn=(.+)$/,
		env: 'SENTRY_DSN',
		dflt: 'https://f68a5bce117743a595d871f3ddac26bf@sentry.io/1432517' // Robomerge sentry project: https://sentry.io/organizations/to/issues/?project=1432517
	},
	behindLoadBalancer: {
		match: /^(-behindLoadBalancer)$/,
		parse: str => str === 'false' ? false : true,
		env: 'ROBO_BEHIND_LOADBALANCER',
		dflt: false
	}
}

const maybeNullArgs = readProcessArgs(COMMAND_LINE_ARGS, watchdogStartupLogger)
if (!maybeNullArgs) {
	process.exit(1)
}
const args = maybeNullArgs

const env = args.epicEnv || (args.nodeEnv === "production" ? "prod" : "dev")
const sentryEnv = `${env}-${args.epicDeployment}`
// Only run Sentry for the main module
if (env === 'prod' 
	&& args.sentryDsn) {
	watchdogStartupLogger.verbose(`(Watchdog) Sentry enabled for environment ${sentryEnv}. Uploading error/event reports to ${args.sentryDsn}`)
	Sentry.init({
		dsn: args.sentryDsn,
		release: VersionReader.getShortVersion(),
		environment: sentryEnv,
		serverName: args.hostInfo,
		integrations: [...Sentry.getDefaultIntegrations({}), Sentry.onUnhandledRejectionIntegration(), Sentry.onUncaughtExceptionIntegration() ]
	});
}

class Watchdog {
	child: ChildProcess | null = null
	statusServer: RoboServer

	shutdown = false
	paused = false
	lastSpawnStart = -1

	lastCrash: string | null = null

	cbMap = new Map<number, Function>()
	nextCbId = 1
	lastError = ""

	private readonly watchdogLogger = new ContextualLogger('Watchdog')

	constructor() {
		// expose a webserver that can be used to check status
		this.statusServer = new RoboServer(args.externalUrl,
			answerLogQueriesFrom(ContextualLogger.store, (name: string, args?: any[]) => this.sendMessage(name, args)),
			() => this.watchdogLogger.getLogTail(), () => this.getLastCrash(), () => this.stopBot(), () => this.startBot(), args.behindLoadBalancer
		)

		setImmediate(() => this.spawnEntryPoint())
		this.respawnTimer = null
		this.memUsageTimer = setInterval(() => {
			if (this.analytics) {
				this.reportSrcDiskUsage()
				this.analytics.reportMemoryUsage('watchdog', process.memoryUsage().heapUsed)
				this.analytics.reportBranchesRequests(branchesRequests)
			}
		}, MEM_USAGE_INTERVAL_SECONDS * 1000)
	}

	/** Report disk usage for /src, where the Perforce workspaces live.
	 *  Uses df rather than du, which would have to walk every file in every workspace.
	 */
	private reportSrcDiskUsage() {
		// -k forces 1024-byte blocks so the numbers don't depend on the environment
		const df = spawn('df', ['-Pk', '/src'])

		let output = ''
		df.stdout.on('data', data => { output += data.toString() })

		df.on('error', err =>
			this.watchdogLogger.printException(err, 'Failed to run df for /src disk usage')
		)

		df.on('close', () => {
			// Columns are: filesystem, blocks, used, available, capacity, mountpoint. Indexed from
			// the right, since a filesystem name can contain spaces but the trailing columns can't.
			const line = output.split('\n').find(l => l.trimEnd().endsWith(' /src'))
			const cols = line ? line.trim().split(/\s+/) : []
			if (cols.length < 6) {
				this.watchdogLogger.warn(`Could not parse df output for /src: ${output}`)
				return
			}

			const usedKib = parseInt(cols[cols.length - 4])
			const availableKib = parseInt(cols[cols.length - 3])
			if (isNaN(usedKib) || isNaN(availableKib)) {
				this.watchdogLogger.warn(`Could not parse df sizes for /src: ${output}`)
				return
			}

			this.analytics.reportDiskUsage('src', usedKib * 1024)
			this.analytics.reportDiskFree('src', availableKib * 1024)
		})
	}

	getLastCrash() {
		return this.lastCrash
	}

	sendMessage(name: string, args?: any[]) {
		return new Promise<Object | null>((done, _fail) => {
			if (this.child && !this.paused) {
				// send the message
				let cbid = this.nextCbId++
				this.cbMap.set(cbid, done)
				this.child.send({cbid, name, args})
			}
			else {
				done(null)
			}
		})
	}

	stopBot() {
		if (!this.paused) {
			this.watchdogLogger.info("Pausing bot")
			this.paused = true
		}

		// cancel any timers
		if (this.respawnTimer) {
			clearTimeout(this.respawnTimer)
			this.respawnTimer = null
		}

		// tell the child to shutdown
		if (this.child !== null) {
			this.child.kill('SIGINT')
		}
	}

	startBot() {
		if (this.paused) {
			this.watchdogLogger.info("Unpausing bot")
			this.paused = false
		}

		// cancel any timers
		if (this.respawnTimer) {
			clearTimeout(this.respawnTimer)
			this.respawnTimer = null
		}

		// respawn now
		if (this.child === null) {
			this.respawn(true)
		}
	}

	startServer() {
		// for now, require HTTPS vault settings - eventually have a proper dev
		// setting that can allow local testing without
		
		const protocol = args.noTLS ? 'http' : 'https'
		if (!args.noTLS) {
			try {
				this.watchdogLogger.info('Checking for files in ' + Session.VAULT_PATH)
				fs.readdirSync(Session.VAULT_PATH)
			}
			catch (err) {
				console.log(err)
				this.statusServer.open(args.watchdogPort, 'http').then(() => 
					this.watchdogLogger.warn(`HTTP web server opened on port ${args.watchdogPort}`)
				)
				return
			}
		} 
		else {
			this.statusServer.open(args.watchdogPort, 'http').then(() => 
				this.watchdogLogger.warn(`HTTP web server opened on port ${args.watchdogPort}`)
			)
			return
		}

		const certFiles = {
			key: args.noTLS ? "" : fs.readFileSync(`${Session.VAULT_PATH}/${tlsKeyFilename}`, 'ascii'),
			cert: args.noTLS ? "" : fs.readFileSync('./certs/robomerge.pem', 'ascii')
		}
		// Removed ca: [fs.readFileSync('./certs/thwate.cer')] - JR 10/4

		this.statusServer.open(args.watchdogPort, protocol, certFiles).then(() => 
			this.watchdogLogger.info(`Web server opened on port ${args.watchdogPort}`)
		)
	}

	private childExited() {
		if (!this.child) {
			return
		}
		this.child = null

		// capture crash logs
		this.lastCrash = this.watchdogLogger.getLogTail()

		// cancel callbacks
		for (const cb of this.cbMap.values()) {
			setTimeout(() => cb(null), 0)
		}
		this.cbMap.clear()
	}

	// spawn the main app
	private spawnEntryPoint() {
		this.lastSpawnStart = process.hrtime()[0]
		this.respawnTimer = null
		if (this.child !== null)
			throw new Error('child is not null')
		const args = process.argv.slice(2);
		this.watchdogLogger.info(`Spawning ${ENTRY_POINT} with args ${args}`)
		let options : ForkOptions = { stdio: ['pipe', 'pipe', 'pipe', 'ipc'] }

		// prevent passing same debugger port under VSCode (FIXME: shouldn't be necessary due to autoAttachChildProcesses)
		let opts = [...process.execArgv];
		for (let i=0;i<opts.length;++i) {
			if (opts[i].startsWith("--inspect-brk="))
				opts[i] = "--inspect";
		}
		options.execArgv = opts;
		
		// fork the child
		this.child = fork(ENTRY_POINT, args, options)
		this.child.once('close', (code, signal) => {
			this.childExited()
			if (code !== null) {
				this.watchdogLogger.warn(`Child process exited with code=${code}\n${this.lastError}`);
				if (code !== 0) {
					this.respawn()
				}
			}
			else {
				this.watchdogLogger.warn(`Child process exited with signal=${signal}`)
				this.respawn()
			}
		})
		this.child.once('error', err => {
			this.watchdogLogger.printException(err, `Error from ${ENTRY_POINT}`)
			this.childExited()
			this.respawn()
		})
		this.child.on('message', (msg: any) => {
			if (this.child === null)
				return
			
			// Capture Sentry information from child process. Should only recieve such a message before it dies
			if (msg.sentry && msg.error) {
				const childErr = new Error(msg.error.message)
				childErr.stack = msg.error.stack
				childErr.name = msg.error.name

				this.watchdogLogger.error(`Watchdog: ${ENTRY_POINT} sent error message for Sentry: ${msg.error.message}`)
				Sentry.withScope((scope) => {
					scope.setTag('handled', 'no')
					Sentry.captureException(childErr)
				})
				
				return
			}

			// Capture log events from child process.
			if (msg.logmsg) {
				this.watchdogLogger.addToTail(msg.logmsg)
				return
			}
			if (msg.logentry) {
				ContextualLogger.store.add(msg.logentry)
				return
			}

			let callback = this.cbMap.get(msg.cbid)
			if (callback !== undefined) {
				this.cbMap.delete(msg.cbid)
				if (msg.error)
					this.watchdogLogger.error(msg.error)
				callback(msg.args)
			}
		})
		this.child.stderr!.on('data', (chunk) => {
			this.lastError = chunk.toString();
			process.stderr.write(chunk)
		})
		this.child.stdout!.on('data', (chunk) => {
			process.stdout.write(chunk)
		})
	}

	respawn(now?: boolean) {
		if (this.shutdown || this.paused) {
			return // shutting down or paused
		}
		if (this.respawnTimer) {
			return // already queued
		}
		if (!AUTO_RESPAWN && !now)
		{
			this.watchdogLogger.info("Not configured to auto respawn")
			return
		}

		// log respawn
		this.watchdogLogger.info('---------------------------------------------------------------------')
		let delay = now ? 0 : RESPAWN_DELAY
		this.watchdogLogger.info(`Respawning in ${delay} seconds`)
		this.respawnTimer = setTimeout(() => this.spawnEntryPoint(), delay * 1000);
	}

	shutDownProcess(sig: NodeJS.Signals) {
		this.watchdogLogger.info(`Watchdog caught ${sig} (will not reboot)`)
		if (this.shutdown) {
			this.watchdogLogger.info("Immediate exit")
			process.exit()
		}

		this.shutdown = true
		this.stopBot()

		// close the status server
		if (this.statusServer) {
			this.watchdogLogger.info('Closing Web Status server')
			this.statusServer.close().then(() =>
				this.watchdogLogger.info('Web server closed.')
			)
		}

		if (this.analytics) {
			this.analytics.stop()
		}

		clearTimeout(this.memUsageTimer)

		setTimeout(() => {
			const dump = (x: any) => (x.constructor ? x.constructor.name : x);

			const proc = process as any
			const handles = proc._getActiveHandles()
			if (handles.length !== 0) {
				this.watchdogLogger.info('Active handles: ' + handles.map(dump))
			}

			const requests = proc._getActiveRequests()
			if (requests.length !== 0) {
				this.watchdogLogger.info('Active requests: ' + requests.map(dump))
			}
		}, 3000);
	}

	private analytics!: Analytics

	private respawnTimer: ReturnType<typeof setTimeout> | null = null
	private memUsageTimer: ReturnType<typeof setTimeout>
}

const watchdog = new Watchdog
async function onSignal(sig: NodeJS.Signals) {
	const signalLogger = new ContextualLogger('Watchdog Signal')
	await closeSentry(signalLogger)
	watchdog.shutDownProcess(sig)
}

process.on('SIGINT', onSignal)
process.on('SIGTERM', onSignal) // docker stop sends SIGTERM

async function bootstrapWatchdog() {
	try {
		if (configDirIsDepotPath()) {
			const vault = new Vault(Session.VAULT_PATH, watchdogStartupLogger)
			await initializePerforce(watchdogStartupLogger, vault, false)
		}
		await Session.ensureLdapConfig(watchdogStartupLogger)
	}
	catch (err) {
		watchdogStartupLogger.printException(err, 'Failed to load auth config at startup; will retry on first login')
	}
	watchdog.startServer()
}
bootstrapWatchdog()
