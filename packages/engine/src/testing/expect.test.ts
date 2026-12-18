import { beforeEach, describe, expect, it } from "./index";

describe("toBe", () => {
    it("passes for equal primitives and the same table", () => {
        const table = { a: 1 };
        expect(3).toBe(3);
        expect("cog").toBe("cog");
        expect(table).toBe(table);
    });

    it("fails for different values and for equal but separate tables", () => {
        expect(() => expect(1).toBe(2)).toThrow("expected 1 to be 2");
        expect(() => expect({}).toBe({})).toThrow("to be");
    });

    it("reverses with not", () => {
        expect(1).not.toBe(2);
        expect(() => expect(1).not.toBe(1)).toThrow("expected 1 not to be 1");
    });
});

describe("toEqual", () => {
    it("compares nested tables and arrays deeply", () => {
        expect({ a: [1, 2, { b: "c" }], d: { e: true } }).toEqual({ a: [1, 2, { b: "c" }], d: { e: true } });
        expect([]).toEqual([]);
    });

    it("treats a missing key and an undefined one as equal", () => {
        expect({ a: 1, b: undefined }).toEqual({ a: 1 });
        expect({ a: 1 }).toEqual({ a: 1, b: undefined });
    });

    it("names the path that differs", () => {
        const actual = { players: [{ name: "a" }, { name: "c" }] };
        const expected = { players: [{ name: "a" }, { name: "b" }] };
        expect(() => expect(actual).toEqual(expected)).toThrow(
            'at .players[1].name: expected "b", received "c"',
        );
    });

    it("names an extra key and a different array length", () => {
        expect(() => expect({ a: 1, z: 2 }).toEqual({ a: 1 })).toThrow("at .z: expected undefined, received 2");
        expect(() => expect([1, 2]).toEqual([1])).toThrow("at [1]: expected undefined, received 2");
    });

    it("reports a top-level difference", () => {
        expect(() => expect(1).toEqual(2)).toThrow("at the top: expected 2, received 1");
    });

    it("reverses with not", () => {
        expect({ a: 1 }).not.toEqual({ a: 2 });
        expect(() => expect([1]).not.toEqual([1])).toThrow("not to equal");
    });
});

describe("toThrow", () => {
    it("passes when the function throws, matching text if given", () => {
        expect(() => {
            throw new Error("out of cogs");
        }).toThrow();
        expect(() => {
            throw new Error("out of cogs");
        }).toThrow("of cogs");
    });

    it("fails when the function returns or the text does not match", () => {
        expect(() => expect(() => 1).toThrow()).toThrow("but it returned");
        expect(() =>
            expect(() => {
                throw new Error("a");
            }).toThrow("b"),
        ).toThrow('to throw "b", but it threw "a"');
    });

    it("reverses with not", () => {
        expect(() => 1).not.toThrow();
        expect(() =>
            expect(() => {
                throw new Error("a");
            }).not.toThrow(),
        ).toThrow("not to throw");
    });

    it("rejects a value that is not a function", () => {
        expect(() => expect(1).toThrow()).toThrow("expected a function");
    });
});

describe("toBeTruthy", () => {
    it("follows JavaScript truthiness, not Lua's", () => {
        expect(1).toBeTruthy();
        expect("x").toBeTruthy();
        expect({}).toBeTruthy();
        expect(0).not.toBeTruthy();
        expect("").not.toBeTruthy();
        expect(false).not.toBeTruthy();
        expect(undefined).not.toBeTruthy();
        expect(0 / 0).not.toBeTruthy();
    });

    it("fails with the value", () => {
        expect(() => expect(0).toBeTruthy()).toThrow("expected 0 to be truthy");
    });
});

describe("toHaveLength", () => {
    it("measures strings and arrays", () => {
        expect("cogs").toHaveLength(4);
        expect([1, 2, 3]).toHaveLength(3);
        expect([]).toHaveLength(0);
        expect([1]).not.toHaveLength(2);
    });

    it("fails with the length received", () => {
        expect(() => expect([1, 2]).toHaveLength(3)).toThrow("to be 3, received 2");
        expect(() => expect(5).toHaveLength(1)).toThrow("expected a string or an array");
    });
});

describe("beforeEach", () => {
    const calls: string[] = [];

    beforeEach(() => {
        calls.push("outer");
    });

    describe("nested", () => {
        beforeEach(() => {
            calls.push("inner");
        });

        it("runs outer hooks before inner ones", () => {
            expect(calls.slice(-2)).toEqual(["outer", "inner"]);
        });
    });

    it("runs only the hooks in scope", () => {
        expect(calls[calls.length - 1]).toBe("outer");
        expect(calls[calls.length - 2]).toBe("inner");
    });
});
