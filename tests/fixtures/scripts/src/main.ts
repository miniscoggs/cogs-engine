import { log } from "@cogs/engine";

import { Tally, checkAll } from "./rules/tally";

function sum(values: number[]): number {
    const tally = new Tally();
    const doubled = [...values, ...values];
    tally.add(...doubled);
    return tally.total();
}

function describe(name: string): string {
    const text = `tally ${name}: ${tostring(sum([1, 2, 3]))}`;
    log(text);
    return text;
}

function validate(value: number): number {
    const checked = checkAll([1, value]); // not a tail call, so the traceback keeps this frame
    return checked.length;
}

export { describe, sum, validate };
