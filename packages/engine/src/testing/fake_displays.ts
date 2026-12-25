// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="../debug/native.d.ts" />

// A fake of the script bridge's display natives, which records what a display draws. Like
// fake_console.ts it is in cogs_native once imported, before the debug code a test imports, and is
// shared by every test in a bundle.

/** One call a display made that shows something. */
interface FakeDrawnItem {
    /** Which, as `@cogs/engine/debug/imgui` names it, eg "button". */
    call: string;
    /** Its label, or the text it shows. */
    label: string;
    /** The label after the ids and tree nodes it is inside, with slashes between, eg "3/Remove". */
    path: string;
    /** The value a control was given, the names of a table's columns or a graph's numbers. */
    value?: unknown;
    /** Whether it is inside a beginDisabled. */
    disabled: boolean;
}

interface FakeDisplay {
    title: string;
    draw: () => void;
}

/** The fake displays, for drawing those debug code defines. Tree nodes, headers and tables are open. */
interface FakeDisplays {
    /** The displays defined, by name. */
    readonly displays: ReadonlyMap<string, Readonly<FakeDisplay>>;
    /** Draws a display once and returns what it drew, in order; what it throws reaches the test. */
    draw(name: string): FakeDrawnItem[];
    /**
     * Draws a display once with one of its buttons pressed.
     *
     * @param name - The display.
     * @param label - The button's label, or enough of the end of its path to tell it from others.
     */
    press(name: string, label: string): FakeDrawnItem[];
    /**
     * Draws a display once with one of its controls changed.
     *
     * @param name - The display.
     * @param label - The control's label, or enough of the end of its path to tell it from others.
     * @param value - What the control returns: of its own type, and one of its choices for a combo.
     */
    set(name: string, label: string, value: boolean | number | string): FakeDrawnItem[];
}

type ScopeCloser = "endChild" | "endDisabled" | "endTable" | "popId" | "treePop" | "unindent";

interface FakeScope {
    closer: ScopeCloser;
    /** Its part of the paths inside it. */
    id?: string;
    disabled?: boolean;
    /** Of a table that has no rows yet. */
    columns?: number;
}

/** What a test does to a control in the draw under way. */
interface FakeInteraction {
    label: string;
    /** The value to set; undefined to press a button. */
    value: boolean | number | string | undefined;
    matches: number;
}

interface FakeDrawing {
    items: FakeDrawnItem[];
    scopes: FakeScope[];
    interaction: FakeInteraction | undefined;
}

const displays = new Map<string, FakeDisplay>();
let current: FakeDrawing | undefined;

/** Returns the draw under way; a script error, as in the engine, outside one. */
function drawing(): FakeDrawing {
    if (current === undefined) {
        throw new Error("ImGui can be called only from a display's draw, while it is shown");
    }
    return current;
}

/**
 * Records a call.
 *
 * @param call - Its name.
 * @param label - Its label or text.
 * @param value - Its value.
 */
function record(call: string, label: string, value?: unknown): FakeDrawnItem {
    const { items, scopes } = drawing();
    const ids = scopes.flatMap(({ id }) => (id === undefined ? [] : [id]));
    const item = { call, label, path: [...ids, label].join("/"), value, disabled: scopes.some(({ disabled }) => disabled === true) };
    items.push(item);
    return item;
}

/**
 * Records a control and returns whether the test's interaction is with it.
 *
 * @param call - Its name.
 * @param label - Its label.
 * @param value - Its value; undefined for a button.
 */
function isTouched(call: string, label: string, value?: unknown): boolean {
    if (label === "") {
        throw new Error("must not be empty; write ##name to show none");
    }
    const { path, disabled } = record(call, label, value);
    const interaction = current?.interaction;
    if (interaction === undefined || (path !== interaction.label && !path.endsWith(`/${interaction.label}`))) {
        return false;
    }
    if (type(interaction.value) !== type(value)) {
        throw new Error(`the ${call} '${path}' takes a ${type(value)}, not a ${type(interaction.value)}`);
    }
    if (disabled) {
        throw new Error(`the ${call} '${path}' is disabled`);
    }
    interaction.matches++;
    return true;
}

/**
 * Records a control with a value and returns the value it now has.
 *
 * @param call - Its name.
 * @param label - Its label.
 * @param value - Its value.
 */
function control<Value extends boolean | number | string>(call: string, label: string, value: Value): Value {
    return isTouched(call, label, value) ? (current?.interaction?.value as Value) : value; // its type was checked
}

/**
 * Opens something that must be closed.
 *
 * @param scope - What.
 */
function open(scope: FakeScope): void {
    drawing().scopes.push(scope);
}

/**
 * Returns the native that closes what is open.
 *
 * @param closer - What closes it.
 */
function close(closer: ScopeCloser): (this: void) => void {
    return () => {
        const { scopes } = drawing();
        const last = scopes[scopes.length - 1];
        if (last?.closer !== closer) {
            throw new Error(last === undefined ? `${closer}: there is nothing to close` : `${closer}: ${last.closer} must come first`);
        }
        scopes.pop();
    };
}

/**
 * Returns the table that rows and columns go to, which has rows from now on.
 *
 * @param call - The call that needs it.
 */
function useTable(call: string): { columns: number | undefined } {
    const inner = [...drawing().scopes].reverse().find(({ closer }) => closer === "endTable" || closer === "endChild");
    if (inner?.closer !== "endTable") {
        throw new Error(`${call}: not inside a beginTable that returned true`);
    }
    const { columns } = inner;
    inner.columns = undefined;
    return { columns };
}

/**
 * Draws a display once.
 *
 * @param name - Its name.
 * @param interaction - What the test does to one of its controls.
 */
function drawDisplay(name: string, interaction?: FakeInteraction): FakeDrawnItem[] {
    const display = displays.get(name);
    if (display === undefined) {
        throw new Error(`no display is called '${name}'`);
    }
    const under: FakeDrawing = { items: [], scopes: [], interaction };
    current = under;
    try {
        display.draw();
    } finally {
        current = undefined;
    }
    const left = under.scopes[under.scopes.length - 1];
    if (left !== undefined) {
        throw new Error(`draw ended without ${left.closer}`);
    }
    if (interaction !== undefined && interaction.matches !== 1) {
        throw new Error(`'${name}' drew ${tostring(interaction.matches)} controls called '${interaction.label}', not one`);
    }
    return under.items;
}

const fakeDisplays: FakeDisplays = {
    displays,
    draw: (name) => drawDisplay(name),
    press: (name, label) => drawDisplay(name, { label, value: undefined, matches: 0 }),
    set: (name, label, value) => drawDisplay(name, { label, value, matches: 0 }),
};

type DisplayNative = Extract<keyof typeof cogs_native, "display_define" | `imgui_${string}`>;

const fakes: Pick<typeof cogs_native, DisplayNative> = {
    display_define: (name, title, _width, _height, draw) => {
        if (displays.has(name)) {
            error(`cannot define the display '${name}': there is already one of that name`, 2);
        }
        displays.set(name, { title, draw });
    },
    imgui_text: (text) => {
        record("text", text);
    },
    imgui_text_colored: (_red, _green, _blue, _alpha, text) => {
        record("textColored", text);
    },
    imgui_text_wrapped: (text) => {
        record("textWrapped", text);
    },
    imgui_separator: () => {
        drawing();
    },
    imgui_same_line: () => {
        drawing();
    },
    imgui_spacing: () => {
        drawing();
    },
    imgui_indent: () => {
        open({ closer: "unindent" });
    },
    imgui_unindent: close("unindent"),
    imgui_push_id: (id) => {
        open({ closer: "popId", id: tostring(id) });
    },
    imgui_pop_id: close("popId"),
    imgui_begin_disabled: (disabled) => {
        open({ closer: "endDisabled", disabled });
    },
    imgui_end_disabled: close("endDisabled"),
    imgui_begin_child: () => {
        open({ closer: "endChild" });
    },
    imgui_end_child: close("endChild"),
    imgui_tooltip: (text) => {
        record("tooltip", text);
    },
    imgui_button: (label) => isTouched("button", label),
    imgui_small_button: (label) => isTouched("smallButton", label),
    imgui_checkbox: (label, value) => control("checkbox", label, value),
    imgui_slider_number: (label, value) => control("sliderNumber", label, value),
    imgui_drag_number: (label, value) => control("dragNumber", label, value),
    imgui_input_number: (label, value) => control("inputNumber", label, value),
    imgui_input_text: (label, value) => control("inputText", label, value),
    imgui_combo: (label, value, choices) => {
        const picked = control("combo", label, value);
        if (picked !== value && !choices.includes(picked)) {
            throw new Error(`'${picked}' is not a choice of '${label}'`);
        }
        return picked;
    },
    imgui_tree_node: (label) => {
        record("treeNode", label);
        open({ closer: "treePop", id: label });
        return true;
    },
    imgui_tree_pop: close("treePop"),
    imgui_collapsing_header: (label) => {
        record("collapsingHeader", label);
        return true;
    },
    imgui_begin_table: (name, columns) => {
        record("beginTable", name);
        open({ closer: "endTable", columns });
        return true;
    },
    imgui_table_headers: (names) => {
        const { columns } = useTable("tableHeaders");
        if (columns === undefined) {
            throw new Error("tableHeaders: must come before the table's rows");
        }
        if (names.length > columns) {
            throw new Error(`tableHeaders: ${tostring(names.length)} names for ${tostring(columns)} columns`);
        }
        record("tableHeaders", names.join(", "), names);
    },
    imgui_table_next_row: () => {
        useTable("tableNextRow");
    },
    imgui_table_next_column: () => {
        useTable("tableNextColumn");
    },
    imgui_end_table: close("endTable"),
    imgui_plot_lines: (label, values) => {
        record("plotLines", label, values);
    },
};
Object.assign(cogs_native, fakes);

export { fakeDisplays };
export type { FakeDisplay, FakeDisplays, FakeDrawnItem };
