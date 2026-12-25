/** @noSelfInFile */

// The functions the script bridge (engine/debug/script) adds to cogs_native in a debug build.
// engine/debug/script reads the function names from this file as engine/game does from
// ../native.d.ts, so keep one declaration per line in the form `function name(`.
declare namespace cogs_native {
    /** Whether something only shows the game or may change it. */
    type DebugTier = "display" | "dev";

    /**
     * What a command's argument takes: a whole number, any number, on or off, one word (or several in
     * double quotes), one of a list, a key by name, or the rest of the line.
     */
    type DebugArgumentType = "int" | "number" | "bool" | "text" | "choice" | "key" | "rest";

    interface DebugArgument {
        name: string;
        type: DebugArgumentType;
        /** Only optional arguments may follow one. */
        optional?: boolean;
    }

    /**
     * What the engine calls, protected: "run" with a command's name and the value of each argument
     * given, or "complete" with its name, the index of a choice argument (from 0) and what is typed
     * of it, which returns the choices.
     */
    type DebugEntry = (request: "run" | "complete", command: string, ...values: unknown[]) => readonly string[] | undefined;

    /** Gives the engine the function to call; the last one given counts. */
    function debug_connect(entry: DebugEntry): void;
    /** Adds a command to the console; a script error when its name is taken or it is malformed. */
    function debug_define_command(name: string, help: string, tier: DebugTier, args: readonly DebugArgument[]): void;
    /** Prints text to the console and the log. */
    function debug_print(text: string): void;

    /**
     * Registers a display, a window whose contents `draw` makes with the imgui_ functions below, each
     * frame it is shown; a script error when its name is taken or not one word. The size is what it
     * first opens at.
     */
    function display_define(name: string, title: string, width: number | undefined, height: number | undefined, draw: () => void): void;

    // Dear ImGui, for a display's draw only: a call from anywhere else is a script error, as is
    // closing what is not the last thing opened, or leaving it open. debug/imgui.ts wraps each and
    // says what it does.
    function imgui_text(text: string): void;
    function imgui_text_colored(red: number, green: number, blue: number, alpha: number, text: string): void;
    function imgui_text_wrapped(text: string): void;
    function imgui_separator(): void;
    function imgui_same_line(): void;
    function imgui_spacing(): void;
    function imgui_indent(width: number | undefined): void;
    function imgui_unindent(): void;
    function imgui_push_id(id: string | number): void;
    function imgui_pop_id(): void;
    function imgui_begin_disabled(disabled: boolean): void;
    function imgui_end_disabled(): void;
    /** A width or height of 0 is what is left of the window's. */
    function imgui_begin_child(name: string, width: number, height: number, border: boolean): void;
    function imgui_end_child(): void;
    function imgui_tooltip(text: string): void;
    function imgui_button(label: string): boolean;
    function imgui_small_button(label: string): boolean;
    function imgui_checkbox(label: string, value: boolean): boolean;
    function imgui_slider_number(label: string, value: number, min: number, max: number, whole: boolean): number;
    function imgui_drag_number(label: string, value: number, speed: number, min: number | undefined, max: number | undefined, whole: boolean): number;
    /** A step of 0 leaves out the step buttons. */
    function imgui_input_number(label: string, value: number, step: number, whole: boolean): number;
    function imgui_input_text(label: string, value: string): string;
    function imgui_combo(label: string, value: string, choices: readonly string[]): string;
    function imgui_tree_node(label: string, openAtFirst: boolean): boolean;
    function imgui_tree_pop(): void;
    function imgui_collapsing_header(label: string, openAtFirst: boolean): boolean;
    function imgui_begin_table(name: string, columns: number): boolean;
    function imgui_table_headers(names: readonly string[]): void;
    function imgui_table_next_row(): void;
    function imgui_table_next_column(): void;
    function imgui_end_table(): void;
    /** A limit left undefined is taken from the values, and a height of 0 is one line's. */
    function imgui_plot_lines(label: string, values: readonly number[], min: number | undefined, max: number | undefined, height: number): void;
}
