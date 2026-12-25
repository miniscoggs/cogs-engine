// eslint-disable-next-line @typescript-eslint/triple-slash-reference -- cogs_native is a global, not a module
/// <reference path="./native.d.ts" />

// The Dear ImGui calls debug displays are drawn with. The window is redrawn every frame, so a control
// is given its value each time and returns what it is now. Every call works only inside the `draw` of
// a display (./displays.ts), and is a script error anywhere else.

import type { ViewColor } from "../view";
import requireScriptLibrary from "./require_library";

requireScriptLibrary("imgui", "imgui_text");

interface ImguiNumberOptions {
    /** Keeps to whole numbers. */
    whole?: boolean;
}

interface ImguiDragOptions extends ImguiNumberOptions {
    /** How much it changes for each point dragged; 1 by default. */
    speed?: number;
    min?: number;
    max?: number;
}

interface ImguiInputNumberOptions extends ImguiNumberOptions {
    /** Adds buttons that change it by this much. */
    step?: number;
}

interface ImguiChildOptions {
    /** In window points; what is left of the window's by default. */
    width?: number;
    /** In window points; what is left of the window's by default. */
    height?: number;
    border?: boolean;
}

interface ImguiOpenOptions {
    /** Whether it is open until the user closes it. */
    open?: boolean;
}

interface ImguiPlotOptions {
    /** The value at the bottom; the least of the values by default. */
    min?: number;
    /** The value at the top; the greatest of the values by default. */
    max?: number;
    /** In window points; 60 by default. */
    height?: number;
}

/**
 * Draws a line of text, or several.
 *
 * @param content - The text.
 */
function text(content: string): void {
    cogs_native.imgui_text(content);
}

/**
 * Draws text in a colour.
 *
 * @param color - The colour, its parts from 0 to 1.
 * @param content - The text.
 */
function textColored(color: ViewColor, content: string): void {
    cogs_native.imgui_text_colored(color.r, color.g, color.b, color.a, content);
}

/**
 * Draws text that wraps at the window's edge.
 *
 * @param content - The text.
 */
function textWrapped(content: string): void {
    cogs_native.imgui_text_wrapped(content);
}

/**
 * Draws a line across.
 */
function separator(): void {
    cogs_native.imgui_separator();
}

/**
 * Puts the next item beside the last one instead of under it.
 */
function sameLine(): void {
    cogs_native.imgui_same_line();
}

/**
 * Leaves a small gap.
 */
function spacing(): void {
    cogs_native.imgui_spacing();
}

/**
 * Moves what follows to the right, until {@link unindent}.
 *
 * @param width - How far; one step by default.
 */
function indent(width?: number): void {
    cogs_native.imgui_indent(width);
}

/**
 * Ends the last {@link indent}.
 */
function unindent(): void {
    cogs_native.imgui_unindent();
}

/**
 * Sets apart the controls up to {@link popId} from others with the same labels, eg those of each row of a
 * list. Two controls with one label and the same ids around them are taken for one.
 *
 * @param id - What is unique about them, eg the row's number.
 */
function pushId(id: string | number): void {
    cogs_native.imgui_push_id(id);
}

/**
 * Ends the last {@link pushId}.
 */
function popId(): void {
    cogs_native.imgui_pop_id();
}

/**
 * Greys out the controls up to {@link endDisabled}, which then take no input.
 *
 * @param disabled - Whether to; false changes nothing but must still be ended.
 */
function beginDisabled(disabled: boolean = true): void {
    cogs_native.imgui_begin_disabled(disabled);
}

/**
 * Ends the last {@link beginDisabled}.
 */
function endDisabled(): void {
    cogs_native.imgui_end_disabled();
}

/**
 * Begins an area that scrolls by itself, up to {@link endChild}.
 *
 * @param name - Its name, which is not shown.
 * @param options - Its size and border.
 */
function beginChild(name: string, options: ImguiChildOptions = {}): void {
    cogs_native.imgui_begin_child(name, options.width ?? 0, options.height ?? 0, options.border ?? false);
}

/**
 * Ends the last {@link beginChild}.
 */
function endChild(): void {
    cogs_native.imgui_end_child();
}

/**
 * Shows text by the pointer while it is over the last item.
 *
 * @param content - The text.
 */
function tooltip(content: string): void {
    cogs_native.imgui_tooltip(content);
}

/**
 * Draws a button and returns whether it was pressed.
 *
 * @param label - What it says; what follows ## is not shown.
 */
function button(label: string): boolean {
    return cogs_native.imgui_button(label);
}

/**
 * Draws a button no taller than text and returns whether it was pressed.
 *
 * @param label - What it says; what follows ## is not shown.
 */
function smallButton(label: string): boolean {
    return cogs_native.imgui_small_button(label);
}

/**
 * Draws a checkbox and returns whether it is now ticked.
 *
 * @param label - Its label, shown beside it; what follows ## in one is not shown.
 * @param value - Whether it is ticked.
 */
function checkbox(label: string, value: boolean): boolean {
    return cogs_native.imgui_checkbox(label, value);
}

/**
 * Draws a slider and returns its value now. Ctrl and a click types one.
 *
 * @param label - Its label, shown beside it; what follows ## in one is not shown.
 * @param value - Its value.
 * @param min - The value at its left end.
 * @param max - The value at its right end.
 * @param options - Whether it keeps to whole numbers.
 */
function sliderNumber(label: string, value: number, min: number, max: number, options: ImguiNumberOptions = {}): number {
    return cogs_native.imgui_slider_number(label, value, min, max, options.whole ?? false);
}

/**
 * Draws a number that is changed by dragging it sideways, and returns it. Ctrl and a click types one.
 *
 * @param label - Its label, shown beside it; what follows ## in one is not shown.
 * @param value - The number.
 * @param options - Its speed and limits.
 */
function dragNumber(label: string, value: number, options: ImguiDragOptions = {}): number {
    return cogs_native.imgui_drag_number(label, value, options.speed ?? 1, options.min, options.max, options.whole ?? false);
}

/**
 * Draws a number to type over and returns it.
 *
 * @param label - Its label, shown beside it; what follows ## in one is not shown.
 * @param value - The number.
 * @param options - Its step buttons.
 */
function inputNumber(label: string, value: number, options: ImguiInputNumberOptions = {}): number {
    return cogs_native.imgui_input_number(label, value, options.step ?? 0, options.whole ?? false);
}

/**
 * Draws a line of text to edit and returns it, changed with each key typed.
 *
 * @param label - Its label, shown beside it; what follows ## in one is not shown.
 * @param value - The text.
 */
function inputText(label: string, value: string): string {
    return cogs_native.imgui_input_text(label, value);
}

/**
 * Draws a drop-down list and returns the choice that is now picked.
 *
 * @param label - Its label, shown beside it; what follows ## in one is not shown.
 * @param value - The choice picked, shown even when it is not in the list.
 * @param choices - The list.
 */
function combo<Choice extends string>(label: string, value: Choice, choices: readonly Choice[]): Choice {
    return cogs_native.imgui_combo(label, value, choices) as Choice; // one of those given
}

/**
 * Draws a line that opens and closes what is under it. Returns whether it is open: only then draw that, and
 * end it with {@link treePop}.
 *
 * @param label - What it says; it must be unique, see {@link pushId}.
 * @param options - Whether it starts open.
 */
function treeNode(label: string, options: ImguiOpenOptions = {}): boolean {
    return cogs_native.imgui_tree_node(label, options.open ?? false);
}

/**
 * Ends the last {@link treeNode} that returned true.
 */
function treePop(): void {
    cogs_native.imgui_tree_pop();
}

/**
 * Draws a heading that opens and closes what is under it. Returns whether it is open; nothing ends it.
 *
 * @param label - What it says; it must be unique, see {@link pushId}.
 * @param options - Whether it starts open.
 */
function collapsingHeader(label: string, options: ImguiOpenOptions = {}): boolean {
    return cogs_native.imgui_collapsing_header(label, options.open ?? false);
}

/**
 * Begins a table. Returns whether any of it can be seen: only then draw its rows, and end it with
 * {@link endTable}.
 *
 * @param name - Its name, which is not shown.
 * @param columns - How many columns it has, up to 511.
 */
function beginTable(name: string, columns: number): boolean {
    return cogs_native.imgui_begin_table(name, columns);
}

/**
 * Draws the table's header row, before any other.
 *
 * @param names - The columns' names, from the left.
 */
function tableHeaders(names: readonly string[]): void {
    cogs_native.imgui_table_headers(names);
}

/**
 * Begins a row, before its first column.
 */
function tableNextRow(): void {
    cogs_native.imgui_table_next_row();
}

/**
 * Moves to the row's next column, or to a new row after the last.
 */
function tableNextColumn(): void {
    cogs_native.imgui_table_next_column();
}

/**
 * Ends the last {@link beginTable} that returned true.
 */
function endTable(): void {
    cogs_native.imgui_end_table();
}

/**
 * Draws numbers as a line graph.
 *
 * @param label - Its label, shown beside it; what follows ## in one is not shown.
 * @param values - The numbers, from the left.
 * @param options - Its limits and height.
 */
function plotLines(label: string, values: readonly number[], options: ImguiPlotOptions = {}): void {
    cogs_native.imgui_plot_lines(label, values, options.min, options.max, options.height ?? 60);
}

export {
    beginChild,
    beginDisabled,
    beginTable,
    button,
    checkbox,
    collapsingHeader,
    combo,
    dragNumber,
    endChild,
    endDisabled,
    endTable,
    indent,
    inputNumber,
    inputText,
    plotLines,
    popId,
    pushId,
    sameLine,
    separator,
    sliderNumber,
    smallButton,
    spacing,
    tableHeaders,
    tableNextColumn,
    tableNextRow,
    text,
    textColored,
    textWrapped,
    tooltip,
    treeNode,
    treePop,
    unindent,
};
export type { ImguiChildOptions, ImguiDragOptions, ImguiInputNumberOptions, ImguiNumberOptions, ImguiOpenOptions, ImguiPlotOptions };
