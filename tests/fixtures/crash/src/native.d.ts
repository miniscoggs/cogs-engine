/** The native of tests/crash's module. */
declare namespace cogs_native {
    type CrashKind = "memory" | "abort" | "exception";
    /** Crashes the process: by a bad memory access, an abort or, once the frame's script is over, an uncaught C++ exception. */
    function crash_on_purpose(kind: CrashKind): void;
}
