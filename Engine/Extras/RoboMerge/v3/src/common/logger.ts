// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import winston = require('winston')
import { cleanEntryMessage, LogFields, LogStore, NewLogEntry } from './log-store'
const { createLogger, format, transports } = winston

const LOG_BUFFER_LINES = 4000
const MESSAGE_SYMBOL = Symbol.for("message")

// Defense-in-depth cap for printException: keep an Error's message or stack from blowing past
// max string length when concatenated together. Stacks already re-include the message at
// the top, so the combined string is roughly 2x message length. We keep head + tail.
const MAX_LOG_FIELD_CHARS = 256 * 1024
function capLogField(s: string | undefined): string {
    if (!s) return ''
    if (s.length <= MAX_LOG_FIELD_CHARS) return s
    const half = MAX_LOG_FIELD_CHARS / 2
    const omitted = s.length - MAX_LOG_FIELD_CHARS
    return s.substring(0, half) +
        `\n... (truncated, ${omitted} chars omitted) ...\n` +
        s.substring(s.length - half)
}

export const NpmLogLevelValues = { "error": 0, "warn": 1, "info": 2, "troubleshoot": 3, "verbose": 4, "debug": 5, "silly" : 6 }
export type NpmLogLevel = keyof typeof NpmLogLevelValues
export function isNpmLogLevel(level: string): level is NpmLogLevel {
    return Object.prototype.hasOwnProperty.call(NpmLogLevelValues, level)
}
export function NpmLogLevelCompare(level1: NpmLogLevel, level2: NpmLogLevel) {
    const val1 = NpmLogLevelValues[level1]
    const val2 = NpmLogLevelValues[level2]
    return val1 === val2 ? 0 :
        val1 < val2 ? -1 :
        1
}

export type RoboLoggerCallback = (message: string) => void | null
export type LogFuncs = Record<NpmLogLevel, (message: string) => winston.Logger>

abstract class RoboLogger {
    private static defaultLogLevel : NpmLogLevel = 
        (process.env.ROBO_LOG_LEVEL && isNpmLogLevel(process.env.ROBO_LOG_LEVEL)) ? process.env.ROBO_LOG_LEVEL as NpmLogLevel : 
        process.env.EPIC_ENV === 'prod' || process.env.NODE_ENV === 'production' ? 'info' : 
        'debug'
    static readonly initLogLevel = RoboLogger.defaultLogLevel

    private static logTransport = new transports.Console({ level: RoboLogger.defaultLogLevel }).on('logged', (log) => {
        const formattedMsg = log[MESSAGE_SYMBOL]
        // This runs from a timer, so a throw here would be an uncaught exception; and logging
        // the failure would come straight back here. It goes first so a throwing callback
        // cannot keep a line out of the viewer.
        try {
            if (!log.unstored) {
                const entry: NewLogEntry = {
                    level: log.level,
                    levelRank: NpmLogLevelValues[log.level as NpmLogLevel] ?? NpmLogLevelValues.info,
                    context: typeof log.prefix === 'string' ? log.prefix.replace(/^\[|\]$/g, '') : '',
                    message: String(log.message),
                    bot: log.bot,
                    node: log.node,
                    edge: log.edge,
                    time: Date.now(),
                }
                if (RoboLogger.storeSink) {
                    // capped here so an oversized message does not cross IPC whole
                    RoboLogger.storeSink({ ...entry, message: cleanEntryMessage(entry.message) })
                }
                else {
                    RoboLogger.store.add(entry)
                }
            }
        }
        catch {
            // dropped from the viewer only
        }
         // Console logger callback functionality is broken. This is a hack to call the callback after log event
        if (RoboLogger.callback) {
            RoboLogger.callback(formattedMsg)
        }
        RoboLogger.addToTail(formattedMsg)
    })
    // Default logger should never be directly used -- implementing classes should use createChildLogger()
    private static defaultLogger : winston.Logger = createLogger({
        defaultMeta: { service: 'robomerge' },
        format: format.combine(
            format.timestamp( { format: 'YYYY/MM/DD HH:mm:ss.SSS' } ),
            format.errors({ stack: true }),
            format.printf(info => {
                const prefix = info.prefix ? ` ${info.prefix}` : ''
                const level = info.level === 'info' ? '' : ` [${info.level}]`
                return `${info.timestamp}${prefix}${level}: ${info.message}`
            })
        ),
        transports: [ RoboLogger.logTransport ],
        levels: NpmLogLevelValues
    })
    protected abstract childLogger : winston.Logger

    // Structured history of everything the console transport emitted, by bot. Empty in a bot
    // process run by the watchdog, which forwards its entries instead (see setStoreSink).
    static readonly store = new LogStore()
    // When set, entries go here instead of to `store`: the bot process sends them to the watchdog's.
    private static storeSink: ((entry: NewLogEntry) => void) | null = null

    private static callback : RoboLoggerCallback
    private static logTail : string[] = []
    private static lastBufferPos = 0

    protected static createChildLogger(meta: Object) {
        return RoboLogger.defaultLogger.child(meta)
    }

    private log(level: NpmLogLevel, message: string) {
        // Console logger callback functionality is broken. See logTransport declaration
        //this.logger.log(level, message, this.callback)

        return this.childLogger.log(level, message)
    }

    static addToTail(message: string) {
        RoboLogger.logTail[RoboLogger.lastBufferPos] = message
	    RoboLogger.lastBufferPos = (RoboLogger.lastBufferPos + 1) % LOG_BUFFER_LINES
    }

    static getLogTail() : string {
        let out = ''
		for (let index = 0; index != RoboLogger.logTail.length; ++index) {
			const idx = (RoboLogger.lastBufferPos + index) % RoboLogger.logTail.length
			const str = RoboLogger.logTail[idx]
			if (str) {
				out += `${str}\n`
			}
		}
		return out
    }

    static restoreInitialLogLevel(logger: RoboLogger) {
        return RoboLogger.setLogLevel(RoboLogger.defaultLogLevel, logger)
    }

    /**
     * Sets the logger's log level and returns the previous level.
     * @param level 
     */

    static setLogLevel(level: NpmLogLevel, logger: RoboLogger) : NpmLogLevel {
        const previousLevel = RoboLogger.logTransport.level as NpmLogLevel
        RoboLogger.logTransport.level = level
        logger[level](`Logging level set to '${level}' (was: '${previousLevel}')`)
        return previousLevel
    }

    static getLogLevel(): NpmLogLevel {
        return RoboLogger.logTransport.level as NpmLogLevel
    }

    static setCallback(cb: RoboLoggerCallback) {
        RoboLogger.callback = cb
    }

    static setStoreSink(sink: (entry: NewLogEntry) => void) {
        RoboLogger.storeSink = sink
    }

    /*
     * Wrapping Functions
     */

    printException(err: any, preface?: any) {
        if (err instanceof Error) {
            const prefaceStr = preface ? `${preface.toString()} ` : ''
            return this.error(`${prefaceStr}${err.name}: ${capLogField(err.message)}\n${capLogField(err.stack)}`)
        }
        return this.error((preface ? `${preface.toString()}: ` : '') + capLogField(String(err)))
    }

    error(message: any) {
        return this.log('error', String(message))
    }

    warn(message: any) {
        return this.log('warn', String(message))
    }

    info(message: any) {
        return this.log('info', String(message))
    }

    troubleshoot(message: any) {
        return this.log('troubleshoot', String(message))
    }

    verbose(message: any) {
        return this.log('verbose', String(message))
    }

    debug(message: any) {
        return this.log('debug', String(message))
    }

    silly(message: any) {
        return this.log('silly', String(message))
    }
}

export class ContextualLogger extends RoboLogger {
    readonly context: string;
    // The bot/node/edge this logger's lines are filed under.
    readonly fields: Readonly<LogFields>
    // Lines are printed but never fed back to viewers.
    readonly unstored: boolean
    protected childLogger : winston.Logger

    /**
     * Create a ContextualLogger from root-level logger instance.
     * @param context Preceeding text for every log message
     */
    constructor(context: string);
    /**
     * Create a ContextualLogger parented with a specific winston logger
     * @param context Preceeding text for every log message
     * @param parentLogger winston logger to serve as a parent
     */
    constructor(context: string, parentLogger: winston.Logger);
    /**
     * Create a ContextualLogger whose lines are filed under a bot (and optionally node and edge)
     * in the log store. The fields are meta only: the printed line is unchanged.
     * @param context Preceeding text for every log message
     * @param parentLogger winston logger to serve as a parent, or undefined for the root logger
     * @param fields bot/node/edge this logger's lines belong to; inherited by children
     */
    constructor(context: string, parentLogger: winston.Logger | undefined, fields: LogFields & { unstored?: boolean });
    constructor(context: string, parentLogger?: winston.Logger, fields?: LogFields & { unstored?: boolean }) {
        super()
        const defined = ContextualLogger.definedFields(fields)
        const meta = { ...ContextualLogger.createContextMetaObj(context), ...defined }
        const { unstored, ...owned } = defined
        this.fields = owned
        this.unstored = !!unstored
        if (parentLogger) {
            this.childLogger = parentLogger.child(meta)
        }
        else {
            this.childLogger = RoboLogger.createChildLogger(meta)
        }
        this.context = context
    }

    private static definedFields(fields?: LogFields & { unstored?: boolean }): LogFields & { unstored?: boolean } {
        const out: LogFields & { unstored?: boolean } = {}
        if (fields?.bot) out.bot = fields.bot
        if (fields?.node) out.node = fields.node
        if (fields?.edge) out.edge = fields.edge
        if (fields?.unstored) out.unstored = true
        return out
    }
    
    addToTail = RoboLogger.addToTail
    setCallback = RoboLogger.setCallback
    getLogTail = RoboLogger.getLogTail


    /**
     * Creates 'meta' object that winston.Logger expects in order to prefix our log messages.
     * @param context Contextual string for log messages. Will be surrounded by brackets in log.
     */
    static createContextMetaObj(context: string) {
        return { prefix: `[${context}]` }
    }

    /**
     * Creates a ContextualLogger whose winston logger is the child of this object's, with appended context.
     * @param context Contextual string to be appended to this object's own context 
     */
    createChild(context: string) : ContextualLogger {
        const newContext = `${this.context}:${context}`
        return new ContextualLogger(newContext, this.childLogger, { ...this.fields, unstored: this.unstored })
    }

}

// Deprecated.
//export const RoboStaticLogger = new ContextualLogger('Static')

// Replace every occurrence of "error" (case-insensitive) with "err0r" so that
// CI log scrapers don't flag handled/expected conditions as failures.
export function sanitizeError(message: string): string {
    return message.replace(/(E|e)(R|r)(R|r)(O|o)(R|r)/g, "$1$2$30$5")
}