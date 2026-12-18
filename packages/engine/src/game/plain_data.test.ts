import { describe, expect, it } from "../testing";
import { checkPlain, clonePlain } from "./plain_data";
import { parsePlain, serialisePlain } from "./plain_text";

describe("clonePlain", () => {
    it("copies nested data with nothing shared", () => {
        const original = { name: "cog", sizes: [1, 2.5], inner: { flags: [true, false], empty: [] } };
        const copy = clonePlain(original);
        expect(copy).toEqual(original);
        expect(copy.inner).not.toBe(original.inner);
        copy.sizes.push(3);
        expect(original.sizes).toHaveLength(2);
    });

    it("rejects what is not plain data, naming the path", () => {
        expect(() => clonePlain({ units: [{ hp: 1 }, { act: () => 1 }] }, "state"))
            .toThrow("state.units[1].act: a function is not plain data");
        const cyclic: { self?: unknown } = {};
        cyclic.self = cyclic;
        expect(() => clonePlain(cyclic, "state")).toThrow("state.self: a table reached twice");
        const shared = { x: 1 };
        expect(() => clonePlain({ first: shared, second: shared }, "state")).toThrow("a table reached twice");
        expect(() => clonePlain({ spriteHandle: 7 }, "state")).toThrow("state.spriteHandle: an engine handle");
        expect(() => clonePlain({ seen: new Set<number>() }, "state")).toThrow("state.seen: a table with a metatable");
        expect(() => clonePlain({ speed: 0 / 0 }, "state")).toThrow("state.speed: NaN");
    });

    it("rejects mixed and holed tables", () => {
        const mixed = [1, 2] as unknown as Record<string, unknown>;
        mixed.extra = true;
        expect(() => checkPlain({ list: mixed }, "state")).toThrow("state.list: a table with both");
        const holed: (number | undefined)[] = [1, 2, 3];
        holed[1] = undefined;
        expect(() => checkPlain(holed, "state")).toThrow("state: an array with a hole");
    });
});

describe("serialisePlain", () => {
    it("writes keys in order whatever order the table was built in", () => {
        const forwards: Record<string, number> = {};
        forwards.alpha = 1;
        forwards.beta = 2;
        const backwards: Record<string, number> = {};
        backwards.beta = 2;
        backwards.alpha = 1;
        expect(serialisePlain(forwards)).toBe("{\"alpha\":1,\"beta\":2}");
        expect(serialisePlain(backwards)).toBe(serialisePlain(forwards));
    });

    it("keeps integers integers and floats exact", () => {
        const threeFloat = 0.5 + 2.5; // a literal 3.0 compiles to the integer 3
        const negativeZero = -0.5 * 0;
        expect(serialisePlain([3, threeFloat, 0.1, negativeZero, 1e300, -7]))
            .toBe("[3,3.0,0.10000000000000001,-0.0,1.0000000000000001e+300,-7]");
        const parsed = parsePlain(serialisePlain([3, threeFloat, 0.1, 1 / 3])) as number[];
        expect(math.type(parsed[0] ?? 0)).toBe("integer");
        expect(math.type(parsed[1] ?? 0)).toBe("float");
        expect(parsed[2]).toBe(0.1);
        expect(parsed[3]).toBe(1 / 3);
    });

    it("writes an empty table as an empty array and reads both back as one", () => {
        expect(serialisePlain({ list: [], record: {} })).toBe("{\"list\":[],\"record\":[]}");
        expect(parsePlain("{\"a\":{},\"b\":[]}")).toEqual({ a: [], b: [] });
    });

    it("escapes strings and round-trips them", () => {
        const text = "quote \" slash \\ line\n tab\t bell\u0007 pound £";
        const written = serialisePlain(text);
        expect(written).toBe("\"quote \\\" slash \\\\ line\\n tab\\t bell\\u0007 pound £\"");
        expect(parsePlain(written)).toBe(text);
        expect(parsePlain("\"\\u00e9\\ud83d\\ude00\\/\"")).toBe("é\u{1F600}/");
    });

    it("round-trips nested state to equal data and the same text", () => {
        const state = { rng: { current: 48271 }, hands: [[1, 2], []], name: "deal", over: false, wobble: 0.25 };
        const text = serialisePlain(state, "state");
        expect(parsePlain(text)).toEqual(state);
        expect(serialisePlain(parsePlain(text))).toBe(text);
    });

    it("rejects what is not plain data, naming the path", () => {
        expect(() => serialisePlain({ list: [1, () => 2] }, "state")).toThrow("state.list[1]: a function");
    });
});

describe("parsePlain", () => {
    it("skips whitespace and drops null fields", () => {
        expect(parsePlain(" { \"a\" : [ 1 , 2 ] , \"b\" : null , \"c\" : true } ")).toEqual({ a: [1, 2], c: true });
    });

    it("names the byte where the text goes wrong", () => {
        expect(() => parsePlain("[1, 2")).toThrow("parsePlain: an array missing a , or ]");
        expect(() => parsePlain("[1, null]")).toThrow("null in an array");
        expect(() => parsePlain("{\"a\" 1}")).toThrow("a field missing its : at byte 6");
        expect(() => parsePlain("[1] x")).toThrow("text after the value");
        expect(() => parsePlain("\"open")).toThrow("an unterminated string");
    });
});
