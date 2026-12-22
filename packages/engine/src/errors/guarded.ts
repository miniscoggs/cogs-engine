// Script errors: everything the engine calls on a game's behalf is called through here, and every
// error it catches goes through reportError, whoever caught it.

/** An error caught in the game's code or the engine's. */
interface CaughtError {
    /** What was running, eg "scene gameplay update". */
    what: string;
    message: string;
    /** With TypeScript files and lines. */
    traceback: string;
}

/**
 * Hands an error to the engine, which logs it, keeps it as the latest and, at the end of the frame,
 * recovers from it by a rung of its ladder (see AppGame.recover). A debug build first stops the
 * game to show it.
 *
 * @param caught - The error.
 */
function reportError(caught: CaughtError): void {
    cogs_native.report_error(caught.what, caught.message, caught.traceback);
}

/**
 * Calls a function protected, reporting what it throws.
 *
 * @param what - What is running, for the report.
 * @param fn - The function.
 * @param args - What to call it with.
 * @returns Whether it returned.
 */
function guarded<Args extends unknown[]>(what: string, fn: (this: void, ...args: Args) => void, ...args: Args): boolean {
    const [message, traceback] = cogs_native.guard(fn, ...args);
    if (message === undefined) {
        return true;
    }
    reportError({ what, message, traceback: traceback ?? "" });
    return false;
}

export { guarded, reportError };
export type { CaughtError };
